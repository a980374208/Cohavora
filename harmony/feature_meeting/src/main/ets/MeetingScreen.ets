// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { abilityAccessCtrl, bundleManager, common, Permissions } from '@kit.AbilityKit';
import { UIUtils, display } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';
import { fileIo as fs, picker } from '@kit.CoreFileKit';
import { sensor } from '@kit.SensorServiceKit';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiTranslationWorkingMode,
  AppearanceMode,
  AppLocale,
  AppStrings,
  ChatAttachmentMetadata,
  ChatMessage,
  CohavoraLazyDataSource,
  CopilotActionItemUi,
  CopilotContextChipKind,
  CopilotConversationUiState,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotSlashCommand,
  MediaIntentOutcome,
  MeetingMinutesSource,
  MeetingRoomStoreV2,
  MeetingSpeechMode,
  MeetingUiState,
  ParticipantRole,
  ParticipantTileVm,
  ParticipantUiState,
  QosMetricsSnapshot,
  QosTier,
  RecordingPhase,
  TranscriptSegment,
  UserSettings,
  VideoQualityPreset,
  ViewportTransformState,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  buildRepeatVirtualScrollOptions,
  createDefaultUserSettings,
  createEmptyQosSnapshot,
  createIdleCopilotConversationState,
  createIdleVoiceInputState,
  createInitialMeetingUiState,
  resolveTranslationProfile
} from 'core_model';
import {
  KernelNativeBridge,
  KernelTrackSource,
  NativeE2eeStatus
} from 'core_kernel';
import {
  AvatarCircleV2,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraOutlineButton,
  CohavoraPrimaryButton,
  CohavoraTestTags,
  CopilotChatPanel,
  StatusBadgePill,
  StatusBadgeTone,
  ZoomableShareViewportContainer,
  paletteForMode
} from 'core_designsystem';
import {
  AiEndpointResolver,
  AiMeetingMinutes,
  AiMinutesLlmOptions,
  AiModelCapabilitiesResolver,
  AudioRouteEndpoint,
  AudioRouteKind,
  ChatAttachmentCoordinatorBridge,
  CrashEvidenceRecord,
  MeetingRoomEngine,
  MeetingStateListener,
  ModerationCommandType,
  NativeVideoXComponent,
  OhosFileExporter,
  OhosScreenShareManager,
  QosUpdateListener,
  RoomAgentTranslationConfig,
  StreamCancelHandle,
  StructuredMeetingMinutes
} from 'core_media';
import {
  ActiveScreenShareSheet,
  ScreenShareProtectionSheet,
  ShareFloatingOverlayBar,
  ShareProtectionOptions,
  copyShareProtectionOptions,
  createDefaultShareProtectionOptions,
  toMediaShareOptions
} from 'feature_share';
import { WhiteboardScreen } from 'feature_whiteboard';
import { ShareAnnotationOverlay } from 'feature_annotation';
import { MeetingStrings } from './MeetingStrings';
import { DraggableSpeakerPip, resolvePipSpeaker } from './DraggableSpeakerPip';
import { ParticipantRowDelegate } from './mvd/ParticipantRowDelegate';
import { ChatMessageDelegate } from './mvd/ChatMessageDelegate';
import {
  AudioRouteRowDelegate,
  TranscriptSegmentDelegate
} from './mvd/TranscriptSegmentDelegate';

@Component
struct MeetingDockButton {
  @Prop tag: string = '';
  @Prop label: string = '';
  @Prop active: boolean = false;
  @Prop danger: boolean = false;
  @Prop badgeCount: number = 0;
  onTap: () => void = () => {};

  build() {
    Column({ space: 3 }) {
      Stack({ alignContent: Alignment.TopEnd }) {
        Row() {
          Text(this.label)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(
              this.danger
                ? '#FFFFFFFF'
                : (this.active ? '#FF0B111A' : '#FFE2E8F0')
            )
            .maxLines(1)
        }
        .padding({ left: 8, right: 8 })
        .height(34)
        .justifyContent(FlexAlign.Center)
        .borderRadius(14)
        .backgroundColor(
          this.danger
            ? '#FFEF4444'
            : (this.active ? '#FF2DD4BF' : '#26FFFFFF')
        )

        if (this.badgeCount > 0) {
          Text(this.badgeCount > 99 ? '99+' : this.badgeCount.toString())
            .fontSize(9)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .padding({ left: 4, right: 4, top: 1, bottom: 1 })
            .borderRadius(999)
            .backgroundColor('#FFEF4444')
            .offset({ x: 4, y: -4 })
        }
      }
    }
    .id(this.tag)
    .width('100%')
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      this.onTap();
    })
  }
}

@ComponentV2
struct MeetingAudioMeterBadgeV2 {
  @Param tile: ParticipantTileVm = new ParticipantTileVm();

  build() {
    Row({ space: 6 }) {
      Circle()
        .width(7)
        .height(7)
        .fill(this.tile.micMuted ? '#FFEF4444' : (this.tile.isSpeaking ? '#FF2DD4BF' : '#FF94A3B8'))
      if (!this.tile.micMuted && this.tile.audioLevel > 0.04) {
        Row()
          .width(Math.min(24, Math.max(4, Math.round(this.tile.audioLevel * 24))))
          .height(3)
          .borderRadius(2)
          .backgroundColor('#FF2DD4BF')
      }
      Text(
        this.tile.isLocal
          ? `${this.tile.displayName} (${MeetingStrings.youBadge()})`
          : this.tile.displayName
      )
        .fontSize(11)
        .fontWeight(FontWeight.Medium)
        .fontColor('#FFFFFFFF')
        .maxLines(1)
        .layoutWeight(1)
    }
    .padding({ left: 10, right: 10, top: 6, bottom: 6 })
    .margin(8)
    .borderRadius(999)
    .backgroundColor('#AA0B111A')
  }
}

@ComponentV2
struct MeetingVideoTileV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param tile: ParticipantTileVm | null = null;
  @Param roomHandle: number = 0;
  @Param voiceOnlyMode: boolean = false;
  @Param mirrorLocalCamera: boolean = true;
  @Param surfaceActive: boolean = true;
  @Param isPinned: boolean = false;
  @Param isSecure: boolean = false;
  @Event onDoubleTapTile: (identity: string) => void = (_id: string) => {};

  @Local firstFrameReady: boolean = false;
  private lastTileBindingSig: string = '';

  aboutToAppear(): void {
    this.lastTileBindingSig = this.computeTileBindingSig();
  }

  private computeTileBindingSig(): string {
    const id: string = this.tile !== null ? this.tile.identity : '';
    const sid: string = this.tile !== null ? this.tile.cameraTrackSid : '';
    const cam: boolean = this.tile !== null ? this.tile.cameraEnabled : false;
    return `${id}|${sid}|${cam ? 1 : 0}|${this.voiceOnlyMode ? 1 : 0}|${this.surfaceActive ? 1 : 0}`;
  }

  @Monitor('tile', 'voiceOnlyMode', 'surfaceActive')
  onTileBindingChanged(): void {
    const sig: string = this.computeTileBindingSig();
    if (sig !== this.lastTileBindingSig) {
      this.lastTileBindingSig = sig;
      this.firstFrameReady = false;
    }
  }

  private shouldShowLiveVideo(): boolean {
    return this.tile !== null && !this.voiceOnlyMode && this.tile.cameraEnabled && this.roomHandle > 0;
  }

  private shouldHideAvatarOverlay(): boolean {
    return this.shouldShowLiveVideo() && this.surfaceActive && this.firstFrameReady;
  }

  build() {
    if (this.tile === null) {
      Column()
        .width('100%')
        .height('100%')
        .borderRadius(16)
        .backgroundColor('#FF111824')
    } else {
      Stack({ alignContent: Alignment.BottomStart }) {
        if (this.shouldShowLiveVideo()) {
          if (this.surfaceActive) {
            NativeVideoXComponent({
              roomHandle: this.roomHandle,
              participantIdentity: this.tile.identity,
              trackSid: this.tile.cameraTrackSid,
              trackSource: KernelTrackSource.CAMERA,
              isLocalCamera: this.tile.isLocal,
              surfaceComponentId: `cohavora_tile_${this.tile.identity}`,
              mirrorHorizontal: this.tile.isLocal && this.mirrorLocalCamera,
              isSecure: this.isSecure,
              placeholderColor: '#FF131B28',
              onFirstFrameRendered: (_bindingKey: string): void => {
                if (this.shouldShowLiveVideo() && this.surfaceActive) {
                  this.firstFrameReady = true;
                }
              }
            })
            .width('100%')
            .height('100%')
          } else {
            Column()
              .width('100%')
              .height('100%')
              .backgroundColor('#FF131B28')
          }
        }

        Column({ space: 8 }) {
          AvatarCircleV2({
            themeMode: this.themeMode,
            displayName: this.tile.displayName,
            imageUrl: this.tile.faceUrl,
            sizeVp: 54,
            highlighted: this.tile.isSpeaking
          })
          if (this.voiceOnlyMode) {
            Text(this.tile.isSpeaking ? 'Speaking' : '')
              .fontSize(11)
              .fontColor('#FF2DD4BF')
          }
        }
        .width('100%')
        .height('100%')
        .justifyContent(FlexAlign.Center)
        .backgroundColor('#FF141D2B')
        .opacity(this.shouldHideAvatarOverlay() ? 0.0 : 1.0)
        .animation({ duration: 150, curve: Curve.EaseOut })
        .hitTestBehavior(HitTestMode.None)

        if (this.isPinned) {
          Text(MeetingStrings.pinBadge())
            .fontSize(10)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FF0B111A')
            .backgroundColor('#FF2DD4BF')
            .padding({ left: 8, right: 8, top: 3, bottom: 3 })
            .borderRadius(999)
            .position({ x: 8, y: 8 })
        }

        MeetingAudioMeterBadgeV2({ tile: this.tile })
      }
      .width('100%')
      .height('100%')
      .borderRadius(16)
      .clip(true)
      .border({
        width: this.isPinned ? 2 : (this.tile.isSpeaking ? 2 : 1),
        color: this.isPinned ? '#FFF59E0B' : (this.tile.isSpeaking ? '#FF2DD4BF' : '#24FFFFFF')
      })
      .gesture(
        TapGesture({ count: 2 }).onAction(() => {
          if (this.tile !== null) {
            this.onDoubleTapTile(this.tile.identity);
          }
        })
      )
    }
  }
}

@ComponentV2
struct MeetingAudioRoutesRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param routes: Array<AudioRouteEndpoint> = [];
  @Event onSelectRoute: (kind: AudioRouteKind) => void = (_k: AudioRouteKind) => {};

  build() {
    List({ space: 8 }) {
      Repeat<AudioRouteEndpoint>(this.routes)
        .each((ri: RepeatItem<AudioRouteEndpoint>) => {
          ListItem() {
            AudioRouteRowDelegate({
              themeMode: this.themeMode,
              kind: ri.item.kind,
              label: ri.item.label,
              selected: ri.item.selected,
              onSelectRoute: (kind: AudioRouteKind) => {
                this.onSelectRoute(kind);
              }
            })
          }
        })
        .key((ep: AudioRouteEndpoint) => `${ep.kind}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.routes.length, true))
    }
    .width('100%')
    .layoutWeight(1)
    .cachedCount(4)
  }
}

@ComponentV2
struct MeetingParticipantsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param storeV2: MeetingRoomStoreV2 = new MeetingRoomStoreV2();
  @Param localIsHost: boolean = false;
  @Event onMuteParticipant: (targetId: string) => void = (_id: string) => {};
  @Event onSpotlightParticipant: (targetId: string) => void = (_id: string) => {};
  @Event onRemoveParticipant: (targetId: string) => void = (_id: string) => {};

  build() {
    List({ space: 8 }) {
      Repeat<ParticipantTileVm>(this.storeV2.participants)
        .each((ri: RepeatItem<ParticipantTileVm>) => {
          ListItem() {
            ParticipantRowDelegate({
              themeMode: this.themeMode,
              identity: ri.item.identity,
              displayName: ri.item.displayName,
              faceUrl: ri.item.faceUrl,
              role: ri.item.role,
              isLocal: ri.item.isLocal,
              isSpeaking: ri.item.isSpeaking,
              micMuted: ri.item.micMuted,
              cameraEnabled: ri.item.cameraEnabled,
              screenShareEnabled: ri.item.screenShareEnabled,
              handRaised: ri.item.handRaised,
              localIsHost: this.localIsHost,
              onMuteParticipant: (targetId: string) => {
                this.onMuteParticipant(targetId);
              },
              onSpotlightParticipant: (targetId: string) => {
                this.onSpotlightParticipant(targetId);
              },
              onRemoveParticipant: (targetId: string) => {
                this.onRemoveParticipant(targetId);
              }
            })
          }
        })
        .key((p: ParticipantTileVm) => p.identity)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.storeV2.participants.length, true))
    }
    .width('100%')
    .layoutWeight(1)
    .cachedCount(5)
  }
}

@ComponentV2
struct MeetingChatRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param messages: Array<ChatMessage> = [];
  @Event onRecall: (mid: string) => void = (_mid: string) => {};
  @Event onPreviewAttachment: (uri: string, name: string, mime: string) => void =
    (_uri: string, _name: string, _mime: string) => {};
  @Event onSaveAttachment: (uri: string, name: string) => void = (_uri: string, _name: string) => {};

  build() {
    List({ space: 4 }) {
      Repeat<ChatMessage>(this.messages)
        .each((ri: RepeatItem<ChatMessage>) => {
          ListItem() {
            ChatMessageDelegate({
              themeMode: this.themeMode,
              messageId: ri.item.messageId,
              senderName: ri.item.senderName,
              text: ri.item.text,
              timestampMs: ri.item.timestampMs,
              isLocal: ri.item.isLocal,
              attachmentName: ri.item.attachment !== null ? ri.item.attachment.fileName : '',
              attachmentBytes: ri.item.attachment !== null ? ri.item.attachment.sizeBytes : 0,
              attachmentLocalUri: ri.item.attachment !== null ? ri.item.attachment.localUri : '',
              attachmentMimeType: ri.item.attachment !== null ? ri.item.attachment.mimeType : '',
              isPrivate: ri.item.isPrivate === true,
              recalled: ri.item.recalled === true,
              transferProgress: ri.item.transferProgress !== undefined ? ri.item.transferProgress : -1,
              transferFailed: ri.item.transferFailed === true,
              onRecall: (mid: string) => {
                this.onRecall(mid);
              },
              onPreviewAttachment: (uri: string, name: string, mime: string) => {
                this.onPreviewAttachment(uri, name, mime);
              },
              onSaveAttachment: (uri: string, name: string) => {
                this.onSaveAttachment(uri, name);
              }
            })
          }
        })
        .key((msg: ChatMessage) => msg.messageId)
        .templateId((msg: ChatMessage) => msg.isLocal ? 'local' : 'remote')
        .template('local', (ri: RepeatItem<ChatMessage>) => {
          ListItem() {
            ChatMessageDelegate({
              themeMode: this.themeMode,
              messageId: ri.item.messageId,
              senderName: ri.item.senderName,
              text: ri.item.text,
              timestampMs: ri.item.timestampMs,
              isLocal: true,
              attachmentName: ri.item.attachment !== null ? ri.item.attachment.fileName : '',
              attachmentBytes: ri.item.attachment !== null ? ri.item.attachment.sizeBytes : 0,
              attachmentLocalUri: ri.item.attachment !== null ? ri.item.attachment.localUri : '',
              attachmentMimeType: ri.item.attachment !== null ? ri.item.attachment.mimeType : '',
              isPrivate: ri.item.isPrivate === true,
              recalled: ri.item.recalled === true,
              transferProgress: ri.item.transferProgress !== undefined ? ri.item.transferProgress : -1,
              transferFailed: ri.item.transferFailed === true,
              onRecall: (mid: string) => {
                this.onRecall(mid);
              },
              onPreviewAttachment: (uri: string, name: string, mime: string) => {
                this.onPreviewAttachment(uri, name, mime);
              },
              onSaveAttachment: (uri: string, name: string) => {
                this.onSaveAttachment(uri, name);
              }
            })
          }
        })
        .template('remote', (ri: RepeatItem<ChatMessage>) => {
          ListItem() {
            ChatMessageDelegate({
              themeMode: this.themeMode,
              messageId: ri.item.messageId,
              senderName: ri.item.senderName,
              text: ri.item.text,
              timestampMs: ri.item.timestampMs,
              isLocal: false,
              attachmentName: ri.item.attachment !== null ? ri.item.attachment.fileName : '',
              attachmentBytes: ri.item.attachment !== null ? ri.item.attachment.sizeBytes : 0,
              attachmentLocalUri: ri.item.attachment !== null ? ri.item.attachment.localUri : '',
              attachmentMimeType: ri.item.attachment !== null ? ri.item.attachment.mimeType : '',
              isPrivate: ri.item.isPrivate === true,
              recalled: ri.item.recalled === true,
              transferProgress: ri.item.transferProgress !== undefined ? ri.item.transferProgress : -1,
              transferFailed: ri.item.transferFailed === true,
              onRecall: (mid: string) => {
                this.onRecall(mid);
              },
              onPreviewAttachment: (uri: string, name: string, mime: string) => {
                this.onPreviewAttachment(uri, name, mime);
              },
              onSaveAttachment: (uri: string, name: string) => {
                this.onSaveAttachment(uri, name);
              }
            })
          }
        })
        .virtualScroll(buildRepeatVirtualScrollOptions(this.messages.length, true))
    }
    .width('100%')
    .layoutWeight(1)
    .cachedCount(6)
  }
}

@ComponentV2
struct MeetingTranscriptsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param segments: Array<TranscriptSegment> = [];
  @Param captionDisplayMode: AiCaptionDisplayMode = AiCaptionDisplayMode.BILINGUAL;

  build() {
    List({ space: 8 }) {
      Repeat<TranscriptSegment>(this.segments)
        .each((ri: RepeatItem<TranscriptSegment>) => {
          ListItem() {
            TranscriptSegmentDelegate({
              themeMode: this.themeMode,
              segmentId: ri.item.segmentId,
              speakerName: ri.item.speakerName,
              text: ri.item.text,
              translatedText: ri.item.translatedText ?? '',
              sourceLanguage: ri.item.sourceLanguage ?? '',
              isFinal: ri.item.isFinal,
              startTimeMs: ri.item.startTimeMs,
              captionDisplayMode: this.captionDisplayMode
            })
          }
        })
        .key((seg: TranscriptSegment) => `${seg.segmentId}_${this.captionDisplayMode}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.segments.length, true))
    }
    .width('100%')
    .layoutWeight(1)
    .cachedCount(5)
  }
}

enum MeetingVideoLayout {
  GRID_2X2 = 'grid',
  SPEAKER_FOCUS = 'speaker',
  IMMERSIVE_PIP = 'pip'
}

enum QosDrawerTab {
  OVERVIEW = 'overview',
  VIDEO = 'video',
  AUDIO = 'audio',
  DIAGNOSTICS = 'diag'
}

interface GridPageItem {
  key: string;
  pageIndex: number;
  totalPages: number;
  slots: Array<ParticipantUiState>;
}

function sameGridPageItem(a: GridPageItem, b: GridPageItem): boolean {
  if (a.key !== b.key || a.pageIndex !== b.pageIndex || a.totalPages !== b.totalPages) {
    return false;
  }
  if (a.slots.length !== b.slots.length) {
    return false;
  }
  for (let i = 0; i < a.slots.length; i++) {
    const sa = a.slots[i];
    const sb = b.slots[i];
    if (
      sa.identity !== sb.identity ||
      sa.displayName !== sb.displayName ||
      sa.cameraEnabled !== sb.cameraEnabled ||
      sa.micMuted !== sb.micMuted ||
      sa.isSpeaking !== sb.isSpeaking ||
      sa.cameraTrackSid !== sb.cameraTrackSid
    ) {
      return false;
    }
  }
  return true;
}

interface ChatRecipientOption {
  identity: string;
  label: string;
  selected: boolean;
}

interface RoomAgentLanguageOption {
  code: string;
  label: string;
}

function sameChatRecipientOption(a: ChatRecipientOption, b: ChatRecipientOption): boolean {
  return a.identity === b.identity && a.label === b.label && a.selected === b.selected;
}

@Reusable
@Component
struct ChatRecipientRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop identity: string = '';
  @Prop label: string = '';
  @Prop selected: boolean = false;
  onSelect: (identity: string) => void = (_id: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const idVal = params['identity'];
    this.identity = typeof idVal === 'string' ? idVal : '';
    const lblVal = params['label'];
    this.label = typeof lblVal === 'string' ? lblVal : '';
    const selVal = params['selected'];
    this.selected = typeof selVal === 'boolean' ? selVal : false;
  }

  build() {
    Row({ space: 8 }) {
      Text(this.label)
        .fontSize(12)
        .fontWeight(this.selected ? FontWeight.Bold : FontWeight.Normal)
        .fontColor(this.selected ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).text)
        .layoutWeight(1)
        .maxLines(1)
      if (this.selected) {
        Text('✓')
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).accent)
      }
    }
    .width('100%')
    .padding({ left: 10, right: 10, top: 8, bottom: 8 })
    .borderRadius(10)
    .backgroundColor(
      this.selected ? paletteForMode(this.themeMode).accentSoft : paletteForMode(this.themeMode).surfaceAlt
    )
    .onClick(() => {
      this.onSelect(this.identity);
    })
  }
}

enum MeetingActiveSheet {
  NONE = 'none',
  MORE = 'more',
  AUDIO_ROUTE = 'audio_route',
  SHARE_PROTECTION = 'share_protection',
  ACTIVE_SHARE = 'active_share',
  LEAVE_CONFIRM = 'leave_confirm',
  E2EE_RECOVER = 'e2ee_recover',
  PARTICIPANTS = 'participants',
  CHAT = 'chat',
  MINUTES = 'minutes',
  QOS_DRAWER = 'qos_drawer'
}

@Component
export struct MeetingScreen {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  meetingEngine: MeetingRoomEngine | null = null;
  pipComponentController: XComponentController | null = null;
  @Prop pipSurfaceId: string = 'cohavora_meeting_pip_surface';
  @Prop @Watch('onPipActiveChanged') pipActive: boolean = false;
  @Prop @Watch('onUserSettingsPropChanged') userSettings: UserSettings = createDefaultUserSettings();
  @Prop initialShareOptions: ShareProtectionOptions = createDefaultShareProtectionOptions();
  @Prop @Watch('onExternalLandscapeChanged') landscapeShareRequested: boolean = false;
  @Prop canHostEndAll: boolean = true;
  @Prop @Watch('onCopilotMessagesPropChanged') copilotMessages: Array<CopilotMessageUi> = [];
  @Prop copilotBusy: boolean = false;
  @Prop copilotConversationState: CopilotConversationUiState = createIdleCopilotConversationState();
  @Prop copilotEndpointConfigured: boolean = false;
  @Prop copilotProfileSummary: string = '';
  @Prop copilotPendingImages: Array<CopilotImageAttachment> = [];
  @Prop voiceInputState: VoiceInputUiState = createIdleVoiceInputState();
  @Prop minutesGenerating: boolean = false;
  @Prop minutesErrorText: string = '';
  @Prop minutesSourceLabel: string = '';
  @Prop copilotSlashCommands: Array<CopilotSlashCommand> = [];
  @Prop copilotQuickPromptHints: Array<string> = [];
  @Prop @Watch('onReopenCopilotNonceChanged') reopenCopilotNonce: number = 0;

  onLeaveCompleted: (endAllForRoom: boolean) => void = (_endAll: boolean) => {};
  onAskCopilot: (prompt: string) => void = (_p: string) => {};
  onCancelCopilot: () => void = () => {};
  onConfirmCopilotAction: (actionId: string) => void = (_id: string) => {};
  onRejectCopilotAction: (actionId: string) => void = (_id: string) => {};
  onClearCopilot: () => void = () => {};
  onSendCopilotPrompt?: (text: string, chips: Array<CopilotContextChipKind>) => void;
  onChangeCopilotChatMode?: (mode: AiChatMode) => void;
  onToggleCopilotE2eeAuth?: (authorized: boolean) => void;
  onCreateCopilotSession?: () => void;
  onSwitchCopilotSession?: (sessionId: string) => void;
  onRenameCopilotSession?: (sessionId: string, newTitle: string) => void;
  onDeleteCopilotSession?: (sessionId: string) => void;
  onExportCopilotMarkdown?: () => void;
  onRetryCopilotLastTurn?: () => void;
  onRegenerateCopilotMessage?: (messageId: string) => void;
  onEditAndResendCopilotMessage?: (messageId: string, newText: string, chips: Array<CopilotContextChipKind>) => void;
  onToggleCopilotChip?: (chip: CopilotContextChipKind) => void;
  onCopilotSlashCommand?: (command: CopilotSlashCommand) => void;
  onOpenAiSettings?: (subTab?: 'config' | 'speech' | 'copilot', highlightId?: string) => void;
  onCancelAiMinutes?: () => void;
  onPickCopilotImages?: () => void;
  onRemovePendingCopilotImage?: (id: string) => void;
  onToggleCopilotVoiceInput?: () => void;
  onCancelCopilotVoiceInput?: () => void;
  onClearCopilotVoiceInputError?: () => void;
  onSwitchShareSource?: () => void;
  onChangeCaptionDisplayMode?: (mode: AiCaptionDisplayMode) => void;
  onSaveGeneratedMinutes: (minutes: StructuredMeetingMinutes) => void = (_m: StructuredMeetingMinutes) => {};
  onOpenShareConsole: () => void = () => {};
  onOpenWhiteboardScreen: () => void = () => {};
  onOpenSubWindowAnnotation: () => void = () => {};
  onShareOptionsChanged: (next: ShareProtectionOptions) => void = (_opts: ShareProtectionOptions) => {};
  onPrivacyShieldActiveChanged: (active: boolean) => void = (_active: boolean) => {};
  onToggleShareOrientation: () => void = () => {};
  onLandscapeLockChanged: (locked: boolean) => void = (_locked: boolean) => {};
  onRequestManualPip: () => void = () => {};
  onRemoveParticipantRest: (targetIdentity: string) => void = (_id: string) => {};
  onTransferHostRest: (targetIdentity: string) => void = (_id: string) => {};

  @State meetingState: MeetingUiState = createInitialMeetingUiState();
  @State roomHandle: number = 0;
  @State shareOptions: ShareProtectionOptions = createDefaultShareProtectionOptions();
  @State sharePaused: boolean = false;
  @State shareElapsedMs: number = 0;
  @State shareZoomScale: number = 1.0;
  @State remoteShareFrameWidth: number = 0;
  @State remoteShareFrameHeight: number = 0;
  @State pipCollapsed: boolean = false;
  @State voiceOnlyMode: boolean = false;
  @State annotationOverlayActive: boolean = false;
  @State annotationDrawMode: boolean = true;
  @State showInlineWhiteboard: boolean = false;
  @State currentPagerIndex: number = 0;
  @State videoLayout: MeetingVideoLayout = MeetingVideoLayout.GRID_2X2;
  @State userPickedLayout: boolean = false;
  @State gridPageIndex: number = 0;
  @State gridPageCount: number = 1;
  @State pipSwappedLocalFirst: boolean = false;
  @State landscapeLocked: boolean = false;
  @State meetingElapsedText: string = '00:00';
  @State toastBannerText: string = '';
  @State shareStarting: boolean = false;

  @State sheetVisible: boolean = false;
  @State activeSheet: MeetingActiveSheet = MeetingActiveSheet.NONE;
  @State qosDrawerTab: QosDrawerTab = QosDrawerTab.OVERVIEW;
  @State qosLatest: QosMetricsSnapshot = createEmptyQosSnapshot();
  @State qosHistoryCount: number = 0;
  @State diagnosticsCrashCount: number = 0;

  @State chatInputText: string = '';
  @State selectedChatRecipientId: string = '';
  @State chatRecipientPickerOpen: boolean = false;
  @State unreadChatCount: number = 0;
  @State e2eeInputPassphrase: string = '';
  @State e2eeRecoveryStatusText: string = '';
  @State qosText: string = '';
  @State generatedMinutes: StructuredMeetingMinutes | null = null;
  @State generatingMinutes: boolean = false;
  @State localMinutesErrorText: string = '';
  @State minutesSheetTab: 'minutes' | 'copilot' = 'copilot';
  @State confirmRoomAgent: boolean = false;
  @State agentTranslateEnabled: boolean = false;
  @State agentTargetLang: string = 'zh';
  @State agentOverrideExpanded: boolean = false;
  @State agentOverrideEndpoint: string = '';
  @State agentOverrideModel: string = '';
  @State agentOverrideKey: string = '';
  @State agentOverrideSystemPrompt: string = '';
  @State agentOverrideKeyVisible: boolean = false;
  @State activeCaptionDisplayMode: AiCaptionDisplayMode = AiCaptionDisplayMode.BILINGUAL;
  @State speechMode: MeetingSpeechMode = MeetingSpeechMode.OFF;
  @State speechStatusText: string = '';
  @State activeAudioRoute: AudioRouteKind = AudioRouteKind.SPEAKER;
  @State pipSpeaker: ParticipantUiState | null = null;
  @State audioRoutesSnapshot: Array<AudioRouteEndpoint> = [];
  @State proximityBlackout: boolean = false;

  private readonly storeV2: MeetingRoomStoreV2 = new MeetingRoomStoreV2();
  private v2CompatStoreRef: MeetingRoomStoreV2 | null = null;
  private gridPagesDataSource: CohavoraLazyDataSource<GridPageItem> =
    new CohavoraLazyDataSource<GridPageItem>();
  private chatRecipientDataSource: CohavoraLazyDataSource<ChatRecipientOption> =
    new CohavoraLazyDataSource<ChatRecipientOption>();

  private qosCanvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private qosCanvasCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.qosCanvasSettings);
  private qosCanvasWidth: number = 0;
  private qosCanvasHeight: number = 0;

  private stateListener: MeetingStateListener | null = null;
  private qosListener: QosUpdateListener | null = null;
  private routeListener: ((active: AudioRouteKind, routes: Array<AudioRouteEndpoint>) => void) | null = null;
  private shareStartedAtMs: number = 0;
  private shareTimerId: number = -1;
  private meetingTimerId: number = -1;
  private toastTimerId: number = -1;
  private lastShownErrorBanner: string = '';
  private gravityDebounceTimerId: number = -1;
  private gravitySubscribed: boolean = false;
  private gravityCallback: ((data: sensor.GravityResponse) => void) | null = null;
  private proximitySubscribed: boolean = false;
  private proximityCallback: ((data: sensor.ProximityResponse) => void) | null = null;
  private proximityNear: boolean = false;
  private autoRotatedByGravity: boolean = false;
  private pendingGravityLandscape: boolean | null = null;
  private lastPipTapAtMs: number = 0;
  private lastChatCount: number = 0;
  private lastPipTargetKey: string = '';
  private lastPipRoomHandle: number = 0;
  private attachedPipSurfaceId: string = '';
  private pendingSheetDismissResolve: (() => void) | null = null;
  private pendingSheetDismissTimerId: number = -1;
  private lastHandledReopenCopilotNonce: number = 0;
  private localMinutesCancelHandle: StreamCancelHandle | null = null;
  private localMinutesCanceled: boolean = false;
  private minutesSheetVoiceCanceled: boolean = false;

  aboutToAppear(): void {
    this.activeCaptionDisplayMode = this.userSettings.captionDisplayMode;
    if (deviceInfo.sdkApiVersion >= 19) {
      try {
        this.v2CompatStoreRef = UIUtils.enableV2Compatibility(this.storeV2);
      } catch (_) {
        this.v2CompatStoreRef = this.storeV2;
      }
    } else {
      this.v2CompatStoreRef = this.storeV2;
    }
    this.shareOptions = copyShareProtectionOptions(this.initialShareOptions);
    this.landscapeLocked = this.landscapeShareRequested;
    if (this.meetingEngine !== null) {
      this.applyEngineState(this.meetingEngine.getState());
      this.qosLatest = this.meetingEngine.getLatestQos();
      this.qosHistoryCount = this.meetingEngine.getQosHistory().length;
      this.syncAudioRoutes();
      const sListener: MeetingStateListener = (nextState) => {
        this.applyEngineState(nextState);
      };
      this.stateListener = sListener;
      this.meetingEngine.addStateListener(sListener);

      const qListener: QosUpdateListener = (snap: QosMetricsSnapshot) => {
        this.applyQosSnapshot(snap);
      };
      this.qosListener = qListener;
      this.meetingEngine.addQosListener(qListener);

      const rListener = (active: AudioRouteKind, routes: Array<AudioRouteEndpoint>) => {
        this.activeAudioRoute = active;
        this.audioRoutesSnapshot = routes.slice(0);
        this.updateProximityBlackout();
      };
      this.routeListener = rListener;
      this.meetingEngine.getAudioRouteController().addListener(rListener);
    }
    this.startMeetingElapsedTicker();
    this.startGravityMonitor();
    this.startProximityMonitor();
    if (this.reopenCopilotNonce > 0) {
      this.lastHandledReopenCopilotNonce = this.reopenCopilotNonce;
      this.minutesSheetTab = 'copilot';
      this.openSheet(MeetingActiveSheet.MINUTES);
    }
  }

  onUserSettingsPropChanged(): void {
    this.activeCaptionDisplayMode = this.userSettings.captionDisplayMode;
  }

  onReopenCopilotNonceChanged(): void {
    if (this.reopenCopilotNonce > 0 && this.reopenCopilotNonce !== this.lastHandledReopenCopilotNonce) {
      this.lastHandledReopenCopilotNonce = this.reopenCopilotNonce;
      this.minutesSheetTab = 'copilot';
      this.openSheet(MeetingActiveSheet.MINUTES);
    }
  }

  onCopilotMessagesPropChanged(): void {
  }

  aboutToDisappear(): void {
    if (this.sheetVisible && this.activeSheet === MeetingActiveSheet.MINUTES) {
      this.handleMinutesSheetClosed();
    }
    if (this.generatingMinutes) {
      this.localMinutesCanceled = true;
      this.localMinutesCancelHandle?.cancel();
      this.localMinutesCancelHandle = null;
    }
    this.stopShareTicker();
    this.stopMeetingElapsedTicker();
    this.stopGravityMonitor();
    this.stopProximityMonitor();
    if (this.toastTimerId >= 0) {
      clearTimeout(this.toastTimerId);
      this.toastTimerId = -1;
    }
    this.resolvePendingSheetDismiss();
    if (this.pipComponentController !== null && this.pipSurfaceId.length > 0) {
      try {
        if (this.lastPipRoomHandle > 0) {
          KernelNativeBridge.unbindXComponentSurface(this.lastPipRoomHandle, this.pipSurfaceId);
        }
        if (this.attachedPipSurfaceId.length > 0) {
          KernelNativeBridge.detachXComponentSurface(this.pipSurfaceId);
          this.attachedPipSurfaceId = '';
        }
        KernelNativeBridge.unregisterXComponentSurface(this.pipSurfaceId);
      } catch (_) {}
      this.lastPipTargetKey = '';
      this.lastPipRoomHandle = 0;
    }
    if (this.meetingEngine !== null) {
      if (this.stateListener !== null) {
        this.meetingEngine.removeStateListener(this.stateListener);
      }
      if (this.qosListener !== null) {
        this.meetingEngine.removeQosListener(this.qosListener);
      }
      if (this.routeListener !== null) {
        this.meetingEngine.getAudioRouteController().removeListener(this.routeListener);
      }
    }
    this.stateListener = null;
    this.qosListener = null;
    this.routeListener = null;
    this.v2CompatStoreRef = null;
  }

  private applyEngineState(next: MeetingUiState): void {
    const prevShareId: string = this.meetingState.activeShareParticipantId;
    this.meetingState = next;
    if (prevShareId.trim().length === 0 && next.activeShareParticipantId.trim().length > 0) {
      this.currentPagerIndex = 0;
    }
    if (this.meetingEngine !== null) {
      this.roomHandle = this.meetingEngine.getRoomHandle();
      this.sharePaused = this.meetingEngine.getScreenShareManager().isPaused();
    }
    if (next.screenShareEnabled) {
      if (this.shareStartedAtMs <= 0) {
        this.shareStartedAtMs = Date.now();
      }
      if (this.sheetVisible && this.activeSheet === MeetingActiveSheet.ACTIVE_SHARE) {
        if (this.shareTimerId < 0) {
          this.shareElapsedMs = Math.max(0, Date.now() - this.shareStartedAtMs);
          this.startShareTicker();
        }
      } else {
        this.stopShareTicker();
      }
      this.onPrivacyShieldActiveChanged(this.shareOptions.privacyMode);
    } else {
      this.stopShareTicker();
      this.shareStartedAtMs = 0;
      this.shareElapsedMs = 0;
      this.onPrivacyShieldActiveChanged(false);
    }

    if (!(this.sheetVisible && this.activeSheet === MeetingActiveSheet.CHAT) &&
        next.chatMessages.length > this.lastChatCount) {
      this.unreadChatCount += next.chatMessages.length - this.lastChatCount;
    }
    this.lastChatCount = next.chatMessages.length;

    this.storeV2.syncFromEngineState(next, this.roomHandle);
    this.pipSpeaker = resolvePipSpeaker(
      next.participants,
      next.localIdentity,
      next.pinnedParticipantId,
      next.activeShareParticipantId
    );
    this.syncGridPages(next.participants);
    this.syncChatRecipients(next.participants);
    this.pushViewportPlan();
    this.syncPipSurfaceBinding(next);
    if (this.meetingEngine !== null) {
      this.speechMode = this.meetingEngine.getSpeechMode();
      this.speechStatusText = this.meetingEngine.getSpeechStatusText();
      if (this.speechMode === MeetingSpeechMode.ROOM_AGENT || this.speechMode === MeetingSpeechMode.STARTING) {
        this.confirmRoomAgent = false;
        this.agentOverrideKey = '';
      }
    }
    if (next.errorBanner.trim().length > 0) {
      if (next.errorBanner !== this.lastShownErrorBanner) {
        this.lastShownErrorBanner = next.errorBanner;
        this.showTempToast(next.errorBanner, 4200);
      }
    } else {
      this.lastShownErrorBanner = '';
    }
  }

  onExternalLandscapeChanged(): void {
    if (this.landscapeLocked !== this.landscapeShareRequested) {
      this.landscapeLocked = this.landscapeShareRequested;
    }
  }

  private setLandscapeLocked(locked: boolean): void {
    if (this.landscapeLocked === locked) {
      return;
    }
    this.landscapeLocked = locked;
    this.onLandscapeLockChanged(locked);
  }

  private showTempToast(msg: string, durationMs: number = 2800): void {
    this.toastBannerText = msg;
    if (this.toastTimerId >= 0) {
      clearTimeout(this.toastTimerId);
    }
    this.toastTimerId = setTimeout(() => {
      this.toastBannerText = '';
      this.toastTimerId = -1;
    }, durationMs);
  }

  private startMeetingElapsedTicker(): void {
    this.stopMeetingElapsedTicker();
    this.updateMeetingElapsedText();
    this.meetingTimerId = setInterval(() => {
      this.updateMeetingElapsedText();
    }, 1000);
  }

  private stopMeetingElapsedTicker(): void {
    if (this.meetingTimerId >= 0) {
      clearInterval(this.meetingTimerId);
      this.meetingTimerId = -1;
    }
  }

  private updateMeetingElapsedText(): void {
    const startMs: number = this.meetingEngine !== null ? this.meetingEngine.getMeetingStartedAtMs() : 0;
    const elapsed: number = startMs > 0 ? Math.max(0, Date.now() - startMs) : 0;
    this.meetingElapsedText = AppLocale.formatDurationMs(elapsed);
  }

  private startGravityMonitor(): void {
    this.stopGravityMonitor();
    const cb = (data: sensor.GravityResponse): void => {
      this.handleGravitySample(data.x, data.y, data.z);
    };
    this.gravityCallback = cb;
    try {
      sensor.on(sensor.SensorId.GRAVITY, cb, { interval: 200000000 });
      this.gravitySubscribed = true;
    } catch (_err) {
      this.gravitySubscribed = false;
      this.gravityCallback = null;
    }
  }

  private stopGravityMonitor(): void {
    if (this.gravityDebounceTimerId >= 0) {
      clearTimeout(this.gravityDebounceTimerId);
      this.gravityDebounceTimerId = -1;
    }
    this.pendingGravityLandscape = null;
    if (this.gravitySubscribed && this.gravityCallback !== null) {
      try {
        sensor.off(sensor.SensorId.GRAVITY, this.gravityCallback);
      } catch (_err) {
      }
    }
    this.gravitySubscribed = false;
    this.gravityCallback = null;
  }

  private startProximityMonitor(): void {
    this.stopProximityMonitor();
    const cb = (data: sensor.ProximityResponse): void => {
      this.proximityNear = data.distance < 5;
      this.updateProximityBlackout();
    };
    this.proximityCallback = cb;
    try {
      sensor.on(sensor.SensorId.PROXIMITY, cb, { interval: 200000000 });
      this.proximitySubscribed = true;
    } catch (_err) {
      this.proximitySubscribed = false;
      this.proximityCallback = null;
    }
  }

  private stopProximityMonitor(): void {
    if (this.proximitySubscribed && this.proximityCallback !== null) {
      try {
        sensor.off(sensor.SensorId.PROXIMITY, this.proximityCallback);
      } catch (_err) {
      }
    }
    this.proximitySubscribed = false;
    this.proximityCallback = null;
    this.proximityNear = false;
    this.proximityBlackout = false;
  }

  private updateProximityBlackout(): void {
    this.proximityBlackout = this.proximityNear && this.activeAudioRoute === AudioRouteKind.EARPIECE;
  }

  private handleGravitySample(x: number, y: number, z: number): void {
    const magXY: number = Math.sqrt(x * x + y * y);
    if (Math.abs(z) > 8.5 || magXY < 3.5) {
      return;
    }
    const angleDeg: number = Math.atan2(Math.abs(x), Math.abs(y)) * 180.0 / Math.PI;
    let wantLandscape: boolean | null = null;
    if (angleDeg >= 60) {
      wantLandscape = true;
    } else if (angleDeg <= 30) {
      wantLandscape = false;
    }
    if (wantLandscape === null) {
      return;
    }
    if (this.pendingGravityLandscape === wantLandscape) {
      return;
    }
    this.pendingGravityLandscape = wantLandscape;
    if (this.gravityDebounceTimerId >= 0) {
      clearTimeout(this.gravityDebounceTimerId);
    }
    const target: boolean = wantLandscape;
    this.gravityDebounceTimerId = setTimeout(() => {
      this.gravityDebounceTimerId = -1;
      if (target && !this.landscapeLocked) {
        this.autoRotatedByGravity = true;
        this.setLandscapeLocked(true);
      } else if (!target && this.landscapeLocked && this.autoRotatedByGravity) {
        this.autoRotatedByGravity = false;
        this.setLandscapeLocked(false);
      }
    }, 300);
  }

  private resolveGridPageSize(): number {
    try {
      const perf: deviceInfo.PerformanceClassLevel = deviceInfo.performanceClass;
      if (perf === deviceInfo.PerformanceClassLevel.CLASS_LEVEL_HIGH) {
        return 9;
      }
      if (perf === deviceInfo.PerformanceClassLevel.CLASS_LEVEL_MEDIUM) {
        return 6;
      }
    } catch (_) {
    }
    return 4;
  }

  private syncGridPages(participants: Array<ParticipantUiState>): void {
    const pageSize: number = this.resolveGridPageSize();
    const pageCount: number = Math.max(1, Math.ceil(participants.length / pageSize));
    this.gridPageCount = pageCount;
    if (this.gridPageIndex >= pageCount) {
      this.gridPageIndex = Math.max(0, pageCount - 1);
    }
    const pages: Array<GridPageItem> = [];
    for (let p = 0; p < pageCount; p++) {
      const slice: Array<ParticipantUiState> = participants.slice(p * pageSize, p * pageSize + pageSize);
      pages.push({
        key: `grid_page_${pageSize}_${p}`,
        pageIndex: p,
        totalPages: pageCount,
        slots: slice
      });
    }
    this.gridPagesDataSource.updateItems(
      pages,
      (it: GridPageItem) => it.key,
      sameGridPageItem,
      (it: GridPageItem) => it.key
    );
  }

  private syncChatRecipients(participants: Array<ParticipantUiState>): void {
    let stillPresent: boolean = this.selectedChatRecipientId.length === 0;
    const items: Array<ChatRecipientOption> = [
      {
        identity: '',
        label: MeetingStrings.chatEveryoneOption(),
        selected: this.selectedChatRecipientId.length === 0
      }
    ];
    for (let i = 0; i < participants.length; i++) {
      const p = participants[i];
      if (p.isLocal) {
        continue;
      }
      if (p.identity === this.selectedChatRecipientId) {
        stillPresent = true;
      }
      items.push({
        identity: p.identity,
        label: p.displayName.length > 0 ? p.displayName : p.identity,
        selected: this.selectedChatRecipientId === p.identity
      });
    }
    if (!stillPresent) {
      this.selectedChatRecipientId = '';
      items[0].selected = true;
    }
    this.chatRecipientDataSource.updateItems(
      items,
      (it: ChatRecipientOption) => it.identity,
      sameChatRecipientOption,
      (it: ChatRecipientOption) => `${it.identity}_${it.selected}`
    );
  }

  private effectiveVideoLayout(): MeetingVideoLayout {
    if (!this.userPickedLayout && !this.hasActiveShareStage() && this.meetingState.participants.length === 2) {
      return MeetingVideoLayout.IMMERSIVE_PIP;
    }
    return this.videoLayout;
  }

  private cycleVideoLayout(): void {
    const cur: MeetingVideoLayout = this.effectiveVideoLayout();
    this.userPickedLayout = true;
    if (cur === MeetingVideoLayout.GRID_2X2) {
      this.videoLayout = MeetingVideoLayout.SPEAKER_FOCUS;
    } else if (cur === MeetingVideoLayout.SPEAKER_FOCUS) {
      this.videoLayout = MeetingVideoLayout.IMMERSIVE_PIP;
    } else {
      this.videoLayout = MeetingVideoLayout.GRID_2X2;
    }
    this.pushViewportPlan();
  }

  private resolveLocalParticipant(): ParticipantUiState | null {
    for (let i = 0; i < this.meetingState.participants.length; i++) {
      if (this.meetingState.participants[i].isLocal) {
        return this.meetingState.participants[i];
      }
    }
    return null;
  }

  private resolveImmersivePrimaryParticipant(): ParticipantUiState | null {
    const spotlight: ParticipantUiState | null = this.resolvePrimarySpotlightParticipant();
    const local: ParticipantUiState | null = this.resolveLocalParticipant();
    if (this.pipSwappedLocalFirst && local !== null) {
      return local;
    }
    return spotlight;
  }

  private resolveImmersiveOverlayPip(): ParticipantUiState | null {
    const primary: ParticipantUiState | null = this.resolveImmersivePrimaryParticipant();
    const local: ParticipantUiState | null = this.resolveLocalParticipant();
    if (local !== null && (primary === null || primary.identity !== local.identity)) {
      return local;
    }
    for (let i = 0; i < this.meetingState.participants.length; i++) {
      const p = this.meetingState.participants[i];
      if (primary === null || p.identity !== primary.identity) {
        return p;
      }
    }
    return this.pipSpeaker;
  }

  private resolveSpeakerSecondaryStrip(): Array<ParticipantUiState> {
    const primary: ParticipantUiState | null = this.resolvePrimarySpotlightParticipant();
    const out: Array<ParticipantUiState> = [];
    for (let i = 0; i < this.meetingState.participants.length && out.length < 3; i++) {
      const p = this.meetingState.participants[i];
      if (primary !== null && p.identity === primary.identity) {
        continue;
      }
      out.push(p);
    }
    return out;
  }

  onPipActiveChanged(): void {
    this.syncPipSurfaceBinding(this.meetingState);
  }

  private syncPipSurfaceBinding(next: MeetingUiState): void {
    if (this.pipComponentController === null || this.pipSurfaceId.length === 0) {
      return;
    }
    const handle: number = this.roomHandle;
    if (!this.pipActive || handle <= 0 || !next.connected) {
      if (this.lastPipTargetKey.length > 0) {
        if (this.lastPipRoomHandle > 0) {
          try {
            KernelNativeBridge.unbindXComponentSurface(this.lastPipRoomHandle, this.pipSurfaceId);
          } catch (_) {}
        }
        this.lastPipTargetKey = '';
        this.lastPipRoomHandle = 0;
      }
      if (this.attachedPipSurfaceId.length > 0) {
        try {
          KernelNativeBridge.detachXComponentSurface(this.pipSurfaceId);
        } catch (_) {}
        this.attachedPipSurfaceId = '';
      }
      return;
    }

    let targetIdentity: string = '';
    let targetTrackSid: string = '';
    let targetSource: number = KernelTrackSource.CAMERA;
    if (next.activeShareParticipantId.length > 0 && next.activeShareTrackSid.length > 0) {
      targetIdentity = next.activeShareParticipantId;
      targetTrackSid = next.activeShareTrackSid;
      targetSource = KernelTrackSource.SCREEN_SHARE;
    } else if (this.pipSpeaker !== null && this.pipSpeaker.cameraEnabled && !this.voiceOnlyMode) {
      targetIdentity = this.pipSpeaker.identity;
      targetTrackSid = this.pipSpeaker.cameraTrackSid;
      targetSource = KernelTrackSource.CAMERA;
    }

    if (targetIdentity.length === 0) {
      if (this.lastPipTargetKey.length > 0 && this.lastPipRoomHandle > 0) {
        try {
          KernelNativeBridge.unbindXComponentSurface(this.lastPipRoomHandle, this.pipSurfaceId);
        } catch (_) {}
        this.lastPipTargetKey = '';
        this.lastPipRoomHandle = 0;
      }
      return;
    }

    const nextKey: string = `${handle}:${targetIdentity}:${targetTrackSid}:${targetSource}`;
    if (nextKey === this.lastPipTargetKey) {
      return;
    }
    try {
      const sid: string = this.pipComponentController.getXComponentSurfaceId();
      if (sid.length > 0 && sid !== this.attachedPipSurfaceId) {
        KernelNativeBridge.attachXComponentSurface(this.pipSurfaceId, sid);
        this.attachedPipSurfaceId = sid;
      }
      KernelNativeBridge.bindXComponentSurface(
        handle,
        this.pipSurfaceId,
        targetIdentity,
        targetTrackSid,
        targetSource
      );
      KernelNativeBridge.setXComponentRenderOptions(
        this.pipSurfaceId,
        targetSource === KernelTrackSource.CAMERA &&
          targetIdentity === next.localIdentity &&
          this.userSettings.mirrorLocalCamera,
        true
      );
      this.lastPipTargetKey = nextKey;
      this.lastPipRoomHandle = handle;
    } catch (_) {}
  }

  private applyQosSnapshot(snap: QosMetricsSnapshot): void {
    this.qosLatest = snap;
    if (this.meetingEngine !== null) {
      this.qosHistoryCount = this.meetingEngine.getQosHistory().length;
      this.diagnosticsCrashCount = this.meetingEngine.getRecentCrashRecords().length;
    }
    if (
      this.sheetVisible &&
      this.activeSheet === MeetingActiveSheet.QOS_DRAWER &&
      this.qosDrawerTab === QosDrawerTab.OVERVIEW
    ) {
      this.drawQosSparkline();
    }
    if (!this.userSettings.showNetworkHud && snap.tier === QosTier.EXCELLENT) {
      this.qosText = '';
      return;
    }
    const rttDisplay: number = snap.rttMs >= 0 ? Math.round(snap.rttMs) : 0;
    const lossDisplay: number = snap.packetLossPct >= 0 ? snap.packetLossPct : 0;
    const bw: number = Math.max(0, snap.outboundBitrateKbps, snap.inboundBitrateKbps);
    this.qosText = `${rttDisplay}ms · ${lossDisplay.toFixed(1)}% · ${Math.round(bw)}kbps`;
  }

  private drawQosSparkline(): void {
    const w: number = this.qosCanvasWidth;
    const h: number = this.qosCanvasHeight;
    if (w <= 10 || h <= 10 || this.meetingEngine === null) {
      return;
    }
    const history: Array<QosMetricsSnapshot> = this.meetingEngine.getQosHistory();
    try {
      const c = this.qosCanvasCtx;
      c.clearRect(0, 0, w, h);
      c.fillStyle = '#0E1520';
      c.fillRect(0, 0, w, h);

      c.strokeStyle = '#1E293B';
      c.lineWidth = 1;
      for (let g = 1; g <= 3; g++) {
        const yGrid: number = (h * g) / 4;
        c.beginPath();
        c.moveTo(0, yGrid);
        c.lineTo(w, yGrid);
        c.stroke();
      }
      if (history.length < 2) {
        return;
      }
      let maxKbps: number = 100;
      let maxRtt: number = 100;
      for (let i = 0; i < history.length; i++) {
        const s = history[i];
        maxKbps = Math.max(maxKbps, s.inboundBitrateKbps, s.outboundBitrateKbps);
        maxRtt = Math.max(maxRtt, s.rttMs);
      }
      const stepX: number = w / Math.max(1, history.length - 1);

      // Inbound bitrate (Teal)
      c.strokeStyle = '#2DD4BF';
      c.lineWidth = 2;
      c.beginPath();
      for (let i = 0; i < history.length; i++) {
        const x: number = i * stepX;
        const y: number = h - 8 - ((h - 16) * Math.max(0, history[i].inboundBitrateKbps)) / maxKbps;
        if (i === 0) c.moveTo(x, y);
        else c.lineTo(x, y);
      }
      c.stroke();

      // Outbound bitrate (Sky)
      c.strokeStyle = '#38BDF8';
      c.lineWidth = 2;
      c.beginPath();
      for (let i = 0; i < history.length; i++) {
        const x: number = i * stepX;
        const y: number = h - 8 - ((h - 16) * Math.max(0, history[i].outboundBitrateKbps)) / maxKbps;
        if (i === 0) c.moveTo(x, y);
        else c.lineTo(x, y);
      }
      c.stroke();

      // RTT ms (Amber)
      c.strokeStyle = '#F59E0B';
      c.lineWidth = 1.5;
      c.beginPath();
      for (let i = 0; i < history.length; i++) {
        const x: number = i * stepX;
        const y: number = h - 8 - ((h - 16) * Math.max(0, history[i].rttMs)) / maxRtt;
        if (i === 0) c.moveTo(x, y);
        else c.lineTo(x, y);
      }
      c.stroke();
    } catch (_err) {
    }
  }

  private syncAudioRoutes(): void {
    if (this.meetingEngine === null) {
      return;
    }
    const ctrl = this.meetingEngine.getAudioRouteController();
    this.activeAudioRoute = ctrl.getActiveRoute();
    this.audioRoutesSnapshot = ctrl.listAvailableRoutes().slice(0);
    this.updateProximityBlackout();
  }

  private pushViewportPlan(): void {
    if (this.meetingEngine === null || this.roomHandle <= 0) {
      return;
    }
    let density: number = 2;
    try {
      density = Math.max(1, display.getDefaultDisplaySync().densityPixels);
    } catch (_dErr) {
      density = 2;
    }
    const layout: MeetingVideoLayout = this.effectiveVideoLayout();
    const visible: Array<string> = [];
    let layoutInt: number = 0;
    let maxTiles: number = 4;
    if (this.voiceOnlyMode) {
      maxTiles = 0;
    } else if (layout === MeetingVideoLayout.IMMERSIVE_PIP) {
      layoutInt = 2;
      maxTiles = 2;
      const primary = this.resolveImmersivePrimaryParticipant();
      const overlay = this.resolveImmersiveOverlayPip();
      if (primary !== null) {
        visible.push(primary.identity);
      }
      if (overlay !== null && visible.indexOf(overlay.identity) < 0) {
        visible.push(overlay.identity);
      }
    } else if (layout === MeetingVideoLayout.SPEAKER_FOCUS) {
      layoutInt = 1;
      maxTiles = 4;
      const spotlight = this.resolvePrimarySpotlightParticipant();
      if (spotlight !== null) {
        visible.push(spotlight.identity);
      }
      const strip = this.resolveSpeakerSecondaryStrip();
      for (let i = 0; i < strip.length; i++) {
        if (visible.indexOf(strip[i].identity) < 0) {
          visible.push(strip[i].identity);
        }
      }
    } else {
      layoutInt = 0;
      maxTiles = this.resolveGridPageSize();
      const start: number = Math.max(0, this.gridPageIndex) * maxTiles;
      for (let i = start; i < this.meetingState.participants.length && visible.length < maxTiles; i++) {
        visible.push(this.meetingState.participants[i].identity);
      }
    }
    const baseW: number = this.userSettings.videoQuality === VideoQualityPreset.FULL_HD_1080P ? 1920 : 1280;
    const baseH: number = this.userSettings.videoQuality === VideoQualityPreset.FULL_HD_1080P ? 1080 : 720;
    const scaleFactor: number = layout === MeetingVideoLayout.GRID_2X2 && visible.length > 4
      ? 0.45
      : (layout === MeetingVideoLayout.GRID_2X2 && visible.length > 2 ? 0.6 : 1.0);
    const reqW: number = Math.min(baseW, Math.max(320, Math.round((baseW * scaleFactor * Math.min(3, density)) / 2)));
    const reqH: number = Math.min(baseH, Math.max(240, Math.round((baseH * scaleFactor * Math.min(3, density)) / 2)));
    this.meetingEngine.updateViewportPlan(
      maxTiles,
      reqW,
      reqH,
      this.meetingState.pinnedParticipantId,
      visible,
      layoutInt,
      this.gridPageIndex
    );
  }

  private startShareTicker(): void {
    this.stopShareTicker();
    this.shareTimerId = setInterval(() => {
      if (this.shareStartedAtMs > 0 && !this.sharePaused) {
        this.shareElapsedMs = Date.now() - this.shareStartedAtMs;
      }
    }, 1000);
  }

  private stopShareTicker(): void {
    if (this.shareTimerId >= 0) {
      clearInterval(this.shareTimerId);
      this.shareTimerId = -1;
    }
  }

  private async ensureRuntimePermission(permission: Permissions): Promise<boolean> {
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const atManager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const flags: number = bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION;
      const bundleInfo: bundleManager.BundleInfo = bundleManager.getBundleInfoForSelfSync(flags);
      const tokenId: number = bundleInfo.appInfo.accessTokenId;
      const current: abilityAccessCtrl.GrantStatus = atManager.checkAccessTokenSync(tokenId, permission);
      if (current === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) {
        return true;
      }
      const reqResult = await atManager.requestPermissionsFromUser(ctx, [permission]);
      if (reqResult.authResults.length > 0) {
        return reqResult.authResults[0] === 0;
      }
      return false;
    } catch (_err) {
      return true;
    }
  }

  private async handleMicToggle(): Promise<void> {
    if (this.meetingEngine === null) {
      return;
    }
    const granted: boolean = this.meetingState.micEnabled
      ? true
      : await this.ensureRuntimePermission('ohos.permission.MICROPHONE');
    await this.meetingEngine.toggleMicrophone(granted);
  }

  private async handleCameraToggle(): Promise<void> {
    if (this.meetingEngine === null) {
      return;
    }
    const granted: boolean = this.meetingState.cameraEnabled
      ? true
      : await this.ensureRuntimePermission('ohos.permission.CAMERA');
    await this.meetingEngine.toggleCamera(granted);
  }

  private openActiveShareSheet(): void {
    this.openSheet(MeetingActiveSheet.ACTIVE_SHARE);
    if (this.meetingState.screenShareEnabled) {
      if (this.shareStartedAtMs <= 0) {
        this.shareStartedAtMs = Date.now();
      }
      this.shareElapsedMs = Math.max(0, Date.now() - this.shareStartedAtMs);
      if (this.shareTimerId < 0) {
        this.startShareTicker();
      }
    }
  }

  private closeActiveShareSheet(): void {
    this.dismissSheet();
  }

  private handleShareButtonClick(): void {
    if (this.meetingState.screenShareEnabled) {
      this.openActiveShareSheet();
      return;
    }
    if (this.shareOptions.skipPromptNextTime) {
      this.startLocalScreenShare(this.shareOptions);
    } else {
      this.openSheet(MeetingActiveSheet.SHARE_PROTECTION);
    }
  }

  private async startLocalScreenShare(opts: ShareProtectionOptions): Promise<void> {
    if (this.shareStarting) {
      return;
    }
    this.shareStarting = true;
    try {
      this.shareOptions = copyShareProtectionOptions(opts);
      this.onShareOptionsChanged(this.shareOptions);
      await this.dismissSheetAndWait(350);
      if (this.meetingEngine === null) {
        return;
      }
      if (!this.meetingState.screenShareEnabled) {
        if (!OhosScreenShareManager.isEmulatorDevice()) {
          this.showTempToast(AppStrings.get('share_starting_prompt'), 2500);
        }
        const outcome: MediaIntentOutcome = await this.meetingEngine.toggleScreenShare(
          true,
          toMediaShareOptions(opts)
        );
        if (!outcome.allowed && outcome.reasonMessage.trim().length > 0) {
          this.showTempToast(outcome.reasonMessage, 4500);
        }
      }
    } finally {
      this.shareStarting = false;
    }
  }

  private async stopLocalScreenShare(): Promise<void> {
    this.closeActiveShareSheet();
    this.annotationOverlayActive = false;
    if (this.meetingEngine !== null && this.meetingState.screenShareEnabled) {
      await this.meetingEngine.toggleScreenShare(false, toMediaShareOptions(this.shareOptions));
    }
  }

  private handleShareOptionsLiveUpdate(next: ShareProtectionOptions): void {
    const prevClarity: boolean = this.shareOptions.highClarity;
    this.shareOptions = copyShareProtectionOptions(next);
    this.onShareOptionsChanged(this.shareOptions);
    this.onPrivacyShieldActiveChanged(this.meetingState.screenShareEnabled && next.privacyMode);
    if (this.meetingEngine !== null && this.meetingState.screenShareEnabled) {
      this.meetingEngine.getScreenShareManager().setSystemAudioEnabled(next.captureSystemAudio);
      if (next.highClarity !== prevClarity) {
        this.meetingEngine.setShareHighClarityEnabled(next.highClarity);
      }
    }
  }

  private togglePauseShare(): void {
    if (this.meetingEngine === null || !this.meetingState.screenShareEnabled) {
      return;
    }
    const nextPaused: boolean = !this.sharePaused;
    this.sharePaused = nextPaused;
    this.meetingEngine.getScreenShareManager().setPaused(this.roomHandle, nextPaused);
  }

  private isLocalHost(): boolean {
    return this.meetingState.localRole === ParticipantRole.HOST ||
      (this.meetingState.hostIdentity.length > 0 &&
        this.meetingState.hostIdentity === this.meetingState.localIdentity);
  }

  private hasActiveShareStage(): boolean {
    return this.meetingState.screenShareEnabled ||
      this.meetingState.activeShareParticipantId.trim().length > 0;
  }

  private isShareStagePageActive(): boolean {
    return this.hasActiveShareStage()
      ? this.currentPagerIndex === 0
      : this.currentPagerIndex === 1;
  }

  private isGridPageActive(): boolean {
    return this.hasActiveShareStage()
      ? this.currentPagerIndex === 1
      : this.currentPagerIndex === 0;
  }

  private resolvePrimarySpotlightParticipant(): ParticipantUiState | null {
    const list = this.meetingState.participants;
    if (list.length === 0) {
      return null;
    }
    if (this.meetingState.pinnedParticipantId.length > 0) {
      for (let i = 0; i < list.length; i++) {
        if (list[i].identity === this.meetingState.pinnedParticipantId) {
          return list[i];
        }
      }
    }
    if (this.meetingState.spotlightParticipantId.length > 0) {
      for (let i = 0; i < list.length; i++) {
        if (list[i].identity === this.meetingState.spotlightParticipantId) {
          return list[i];
        }
      }
    }
    for (let i = 0; i < list.length; i++) {
      if (list[i].isSpeaking) {
        return list[i];
      }
    }
    for (let i = 0; i < list.length; i++) {
      if (!list[i].isLocal) {
        return list[i];
      }
    }
    return list[0];
  }

  private gridTileAt(index: number): ParticipantUiState | null {
    if (index < 0 || index >= this.meetingState.participants.length) {
      return null;
    }
    return this.meetingState.participants[index];
  }

  private findParticipantName(identity: string): string {
    for (let i = 0; i < this.meetingState.participants.length; i++) {
      if (this.meetingState.participants[i].identity === identity) {
        return this.meetingState.participants[i].displayName;
      }
    }
    return identity;
  }

  private async pickAndSendAttachment(): Promise<void> {
    if (this.meetingEngine === null) {
      return;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const room: number = this.roomHandle;
      if (room <= 0) return;
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(ctx);
      const selectOpts: picker.DocumentSelectOptions = new picker.DocumentSelectOptions();
      selectOpts.maxSelectNumber = 1;
      const uris: Array<string> = await docPicker.select(selectOpts);
      if (uris.length === 0) {
        return;
      }
      const pickedUri: string = uris[0];
      const parts: Array<string> = pickedUri.split('/');
      const rawName: string = parts.length > 0 ? decodeURIComponent(parts[parts.length - 1]) : 'attachment.bin';
      const safeName: string = rawName.trim().length > 0 ? rawName : `file_${Date.now()}`;
      const cacheTarget: string = `${ctx.cacheDir}/chat_${Date.now()}_${safeName}`;
      const srcFile = await fs.open(pickedUri, fs.OpenMode.READ_ONLY);
      try {
        await fs.copyFile(srcFile.fd, cacheTarget);
      } finally {
        await fs.close(srcFile);
      }
      const meta: ChatAttachmentMetadata | null = await ChatAttachmentCoordinatorBridge.buildMetadataAsync(
        cacheTarget,
        safeName,
        'application/octet-stream'
      );
      if (meta !== null && this.meetingEngine !== null && this.meetingEngine.getRoomHandle() === room) {
        this.meetingEngine.sendChatMessage(this.chatInputText.trim(), meta, this.selectedChatRecipientId);
        this.chatInputText = '';
      }
    } catch (_err) {
    }
  }

  private async previewChatAttachment(localUri: string, fileName: string, mimeType: string): Promise<void> {
    if (localUri.length === 0) {
      return;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      await OhosFileExporter.previewLocalFile(ctx, localUri, fileName, mimeType);
    } catch (_err) {
    }
  }

  private async saveChatAttachment(localUri: string, fileName: string): Promise<void> {
    if (localUri.length === 0) {
      return;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const saved: string = await OhosFileExporter.saveLocalFileWithPicker(ctx, localUri, fileName);
      if (saved.length > 0) {
        this.showTempToast(MeetingStrings.attachmentSavedToast(fileName));
      }
    } catch (_err) {
    }
  }

  private async exportLastRecording(): Promise<void> {
    if (this.meetingEngine === null) {
      return;
    }
    const path: string = this.meetingEngine.getLastRecordingPath();
    if (path.length === 0) {
      this.showTempToast(MeetingStrings.noRecordingAvailableToast());
      return;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const outName: string = `cohavora_${this.meetingState.meetingNumber || 'recording'}_${Date.now()}.wav`;
      const saved: string = await OhosFileExporter.saveLocalFileWithPicker(ctx, path, outName);
      if (saved.length > 0) {
        this.showTempToast(MeetingStrings.recordingSavedToast());
      }
    } catch (_err) {
    }
  }

  private async exportQosDiagnostics(): Promise<void> {
    if (this.meetingEngine === null) {
      return;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const payload: string = this.meetingEngine.buildDiagnosticsExportJson(this.userSettings.serverUrl);
      const saved: string = await OhosFileExporter.saveTextWithPicker(
        ctx,
        `cohavora_diagnostics_${Date.now()}.json`,
        payload
      );
      if (saved.length > 0) {
        this.showTempToast(MeetingStrings.qosDiagnosticsSavedToast());
      }
    } catch (_err) {
    }
  }

  private resolveActiveChatProfileFromSettings(settings: UserSettings): AiAgentProfile | null {
    if (settings.aiProfiles.length === 0) {
      return null;
    }
    const activeId: string = settings.activeAiProfileId.trim();
    for (let i: number = 0; i < settings.aiProfiles.length; i++) {
      if (settings.aiProfiles[i].id === activeId) {
        return settings.aiProfiles[i];
      }
    }
    return settings.aiProfiles[0];
  }

  private isMinutesGenerating(): boolean {
    return this.minutesGenerating || this.generatingMinutes;
  }

  private resolvedMinutesErrorText(): string {
    const propErr: string = this.minutesErrorText.trim();
    if (propErr.length > 0) {
      return propErr;
    }
    return this.localMinutesErrorText.trim();
  }

  private resolvedMinutesSourceBadgeText(): string {
    const propLabel: string = this.minutesSourceLabel.trim();
    if (propLabel.length > 0) {
      return propLabel;
    }
    if (this.generatedMinutes !== null) {
      if (
        this.generatedMinutes.minutesSource === MeetingMinutesSource.AI_GENERATED ||
        this.generatedMinutes.source === 'llm_enhanced'
      ) {
        return AppStrings.get('minutes_source_ai');
      }
      if (this.generatedMinutes.minutesSource === MeetingMinutesSource.MANUAL) {
        return AppStrings.get('minutes_source_manual');
      }
      return AppStrings.get('minutes_source_local_auto');
    }
    return '';
  }

  private resolvedMinutesSourceBadgeTone(): StatusBadgeTone {
    const label: string = this.resolvedMinutesSourceBadgeText();
    if (
      this.generatedMinutes?.minutesSource === MeetingMinutesSource.AI_GENERATED ||
      this.generatedMinutes?.source === 'llm_enhanced' ||
      label === AppStrings.get('minutes_source_ai') ||
      label === 'AI 生成' ||
      label === 'AI Generated'
    ) {
      return StatusBadgeTone.ACCENT;
    }
    if (
      this.generatedMinutes?.minutesSource === MeetingMinutesSource.MANUAL ||
      label === AppStrings.get('minutes_source_manual') ||
      label === '手动整理' ||
      label === 'Manual'
    ) {
      return StatusBadgeTone.NEUTRAL;
    }
    return StatusBadgeTone.SUCCESS;
  }

  private resolvedStructuredActionItems(): Array<CopilotActionItemUi> {
    if (this.generatedMinutes === null || this.generatedMinutes.actionItemsStructured === undefined) {
      return [];
    }
    return this.generatedMinutes.actionItemsStructured;
  }

  private handleCancelAiMinutes(): void {
    this.onCancelAiMinutes?.();
    if (this.generatingMinutes) {
      this.localMinutesCanceled = true;
      this.localMinutesCancelHandle?.cancel();
      this.localMinutesCancelHandle = null;
      this.generatingMinutes = false;
    }
  }

  private async runAiMinutes(): Promise<void> {
    if (this.isMinutesGenerating()) {
      return;
    }
    this.generatingMinutes = true;
    this.localMinutesErrorText = '';
    this.localMinutesCanceled = false;
    const cancelHandle: StreamCancelHandle = { cancel: () => {} };
    this.localMinutesCancelHandle = cancelHandle;
    try {
      const room = this.roomHandle;
      const activeProfile: AiAgentProfile | null = this.resolveActiveChatProfileFromSettings(this.userSettings);
      const endpoint: string = activeProfile !== null && activeProfile.endpointUrl.trim().length > 0
        ? activeProfile.endpointUrl.trim()
        : this.userSettings.assistantEndpointUrl;
      const model: string = activeProfile !== null && activeProfile.model.trim().length > 0
        ? activeProfile.model.trim()
        : this.userSettings.assistantModel;
      const engineKey: string = this.meetingEngine !== null ? this.meetingEngine.getResolvedChatApiKey().trim() : '';
      const apiKey: string = engineKey.length > 0 ? engineKey : this.userSettings.assistantApiKey;
      const llmOptions: AiMinutesLlmOptions = activeProfile !== null
        ? {
            protocol: activeProfile.protocol,
            customHeaders: activeProfile.customHeaders,
            connectTimeoutMs: activeProfile.connectTimeoutMs,
            idleTimeoutMs: activeProfile.idleTimeoutMs,
            reasoningEffort: activeProfile.reasoningEffort,
            meetingNumber: this.meetingState.meetingNumber,
            cancelHandle: cancelHandle
          }
        : {
            meetingNumber: this.meetingState.meetingNumber,
            cancelHandle: cancelHandle
          };
      const result: StructuredMeetingMinutes = await AiMeetingMinutes.generate(
        this.meetingState.title,
        this.meetingState.transcripts,
        endpoint,
        apiKey,
        model,
        (): boolean => this.meetingEngine !== null && this.meetingEngine.getRoomHandle() === room &&
          this.meetingEngine.getState().connected && !this.meetingEngine.getState().e2eeEnabled,
        this.meetingState.chatMessages,
        llmOptions
      );
      if (this.localMinutesCanceled) {
        return;
      }
      this.generatedMinutes = result;
      if (result.errorMessage.trim().length > 0) {
        this.localMinutesErrorText = AppStrings.format('minutes_cloud_failed_notice', result.errorMessage.trim());
      }
      this.onSaveGeneratedMinutes(result);
    } catch (err) {
      if (!this.localMinutesCanceled) {
        const msg: string = err instanceof Error ? err.message : String(err);
        this.localMinutesErrorText = msg.trim().length > 0
          ? AppStrings.format('minutes_cloud_failed_notice', msg.trim())
          : AppStrings.get('error_unknown_with_code');
      }
    } finally {
      this.localMinutesCancelHandle = null;
      this.generatingMinutes = false;
    }
  }

  private async exportGeneratedMinutesMarkdown(): Promise<void> {
    const minutes: StructuredMeetingMinutes | null = this.generatedMinutes;
    if (minutes === null || minutes.markdown.trim().length === 0) {
      return;
    }
    try {
      const safeName: string = (minutes.title.length > 0 ? minutes.title : 'minutes')
        .replace(/[^A-Za-z0-9_\-\u4e00-\u9fa5]/g, '_');
      const saved: string = await OhosFileExporter.saveTextWithPicker(
        this.getUIContext().getHostContext() as common.Context,
        `${safeName}.md`,
        minutes.markdown
      );
      if (saved.length > 0) {
        this.showTempToast(MeetingStrings.minutesExportedToast());
      }
    } catch (_) {}
  }

  private formatBulletListText(items: Array<string>): string {
    if (items.length === 0) {
      return '-';
    }
    const lines: Array<string> = [];
    for (let i: number = 0; i < items.length; i++) {
      lines.push(`• ${items[i]}`);
    }
    return lines.join('\n');
  }

  private isShareContentHidden(): boolean {
    return this.meetingState.screenShareEnabled &&
      !this.meetingState.screenShareCapturedContentVisible &&
      !this.sharePaused &&
      !this.meetingState.screenSharePaused;
  }

  private resolvedCopilotEndpointConfigured(): boolean {
    return this.copilotEndpointConfigured;
  }

  private preferRoomAgentTranslationMode(): boolean {
    return !this.meetingState.e2eeEnabled &&
      this.userSettings.aiPreferRoomAgentTranslation &&
      this.userSettings.translationWorkingMode !== AiTranslationWorkingMode.LOCAL_ONLY;
  }

  private roomAgentLanguageOptions(): Array<RoomAgentLanguageOption> {
    return [
      { code: 'zh', label: this.appLangCode === 'en' ? 'Chinese' : '中文' },
      { code: 'en', label: 'English' },
      { code: 'ja', label: '日本語' },
      { code: 'ko', label: '한국어' },
      { code: 'fr', label: 'Français' },
      { code: 'de', label: 'Deutsch' },
      { code: 'es', label: 'Español' }
    ];
  }

  private resolveDefaultRoomAgentTargetLang(): string {
    const rawState: string = this.meetingState.captionSettings.targetLanguage.trim();
    const rawPref: string = this.userSettings.copilotTranslateTargetLang.trim();
    const raw: string = rawState.length > 0 ? rawState : (rawPref.length > 0 ? rawPref : 'zh');
    const lower: string = raw.toLowerCase();
    if (
      lower === 'zh' ||
      lower === 'zh-cn' ||
      lower === 'zh-hans' ||
      lower === 'zh-tw' ||
      lower === 'zh-hk' ||
      lower === 'zh-hant'
    ) {
      return 'zh';
    }
    const opts: Array<RoomAgentLanguageOption> = this.roomAgentLanguageOptions();
    for (let i: number = 0; i < opts.length; i++) {
      if (opts[i].code.toLowerCase() === lower) {
        return opts[i].code;
      }
    }
    return 'zh';
  }

  private openRoomAgentConfirmForm(): void {
    this.agentTranslateEnabled = this.meetingState.captionSettings.translationEnabled;
    this.agentTargetLang = this.resolveDefaultRoomAgentTargetLang();
    this.agentOverrideExpanded = false;
    this.agentOverrideKeyVisible = false;

    const transProfile: AiAgentProfile = resolveTranslationProfile(this.userSettings);
    const activeChat: AiAgentProfile = this.resolveActiveChatProfileFromSettings(this.userSettings) ?? transProfile;
    const ep: string = transProfile.endpointUrl.trim().length > 0
      ? transProfile.endpointUrl.trim()
      : this.userSettings.assistantEndpointUrl.trim();
    const modOverride: string = (this.userSettings.translationModelOverride ?? '').trim();
    const baseMod: string = transProfile.model.trim().length > 0
      ? transProfile.model.trim()
      : this.userSettings.assistantModel.trim();
    const mod: string = modOverride.length > 0 ? modOverride : baseMod;
    const engineKey: string = this.meetingEngine !== null ? this.meetingEngine.getResolvedChatApiKey().trim() : '';
    const key: string = transProfile.id === activeChat.id
      ? (engineKey.length > 0 ? engineKey : this.userSettings.assistantApiKey.trim())
      : '';
    const sysPrompt: string = (this.userSettings.translationSystemPrompt ?? '').trim();

    this.agentOverrideEndpoint = ep;
    this.agentOverrideModel = mod;
    this.agentOverrideKey = key;
    this.agentOverrideSystemPrompt = sysPrompt;
    this.confirmRoomAgent = true;
  }

  private cancelRoomAgentConfirmForm(): void {
    this.agentOverrideKey = '';
    this.agentOverrideKeyVisible = false;
    this.agentOverrideExpanded = false;
    this.confirmRoomAgent = false;
  }

  private isAgentOverrideLoopbackEndpoint(): boolean {
    const ep: string = this.agentOverrideEndpoint.trim();
    if (ep.length === 0) {
      return false;
    }
    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(ep);
    return host.length > 0 && AiModelCapabilitiesResolver.isLoopbackHost(host);
  }

  private canConfirmRoomAgentStart(): boolean {
    if (!this.agentTranslateEnabled || !this.agentOverrideExpanded) {
      return true;
    }
    const ep: string = this.agentOverrideEndpoint.trim();
    const mod: string = this.agentOverrideModel.trim();
    const key: string = this.agentOverrideKey.trim();
    if (ep.length === 0 || mod.length === 0) {
      return false;
    }
    if (!AiEndpointResolver.isAllowedAiEndpointUri(ep)) {
      return false;
    }
    return key.length > 0 || this.isAgentOverrideLoopbackEndpoint();
  }

  private submitRoomAgentConfirm(): void {
    if (this.meetingEngine === null) {
      this.cancelRoomAgentConfirmForm();
      return;
    }
    const forceTakeover: boolean = this.speechMode === MeetingSpeechMode.CONFLICT;
    const selectedLang: string = this.agentTranslateEnabled
      ? (this.agentTargetLang.trim().length > 0 ? this.agentTargetLang.trim() : 'zh')
      : '';
    let overrideCfg: RoomAgentTranslationConfig | null | undefined = undefined;
    if (!this.agentTranslateEnabled) {
      overrideCfg = null;
    } else if (this.agentOverrideExpanded) {
      const transProfile: AiAgentProfile = resolveTranslationProfile(this.userSettings);
      overrideCfg = {
        endpointUrl: this.agentOverrideEndpoint.trim(),
        apiKey: this.agentOverrideKey.trim(),
        model: this.agentOverrideModel.trim(),
        targetLanguage: selectedLang,
        protocol: transProfile.protocol,
        systemPrompt: this.agentOverrideSystemPrompt.trim(),
        customHeaders: transProfile.customHeaders,
        connectTimeoutMs: transProfile.connectTimeoutMs,
        idleTimeoutMs: transProfile.idleTimeoutMs
      };
    }

    this.agentOverrideKey = '';
    this.agentOverrideKeyVisible = false;
    this.agentOverrideExpanded = false;
    this.confirmRoomAgent = false;

    this.meetingEngine.setTranslationEnabled(this.agentTranslateEnabled, selectedLang);
    this.meetingEngine.startRoomCaptionAgent(forceTakeover, selectedLang, overrideCfg);
  }

  private handleMinutesSheetClosed(): void {
    if (
      !this.minutesSheetVoiceCanceled &&
      this.voiceInputState.target === VoiceInputTarget.MEETING &&
      this.voiceInputState.phase !== VoiceInputPhase.IDLE
    ) {
      this.minutesSheetVoiceCanceled = true;
      this.onCancelCopilotVoiceInput?.();
    }
    this.cancelRoomAgentConfirmForm();
    this.minutesSheetTab = 'copilot';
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

  private exportCopilotConversationFallback(): void {
    const lines: Array<string> = [`# ${MeetingStrings.copilotPanelTitle()}`];
    for (let i: number = 0; i < this.copilotMessages.length; i++) {
      const m: CopilotMessageUi = this.copilotMessages[i];
      const speaker: string = m.role === 'user'
        ? MeetingStrings.copilotUserLabel()
        : (m.role === 'error' ? MeetingStrings.copilotErrorLabel() : MeetingStrings.copilotAssistantLabel());
      lines.push('');
      lines.push(`## ${speaker}`);
      if (m.content.trim().length > 0) {
        lines.push(m.content);
      }
    }
    OhosFileExporter.copyTextToClipboard(lines.join('\n')).catch(() => {});
    this.showTempToast(MeetingStrings.copilotExportedToast());
  }

  private recentOverlayCaptions(): Array<TranscriptSegment> {
    const list: Array<TranscriptSegment> = this.meetingState.transcripts;
    if (list.length <= 2) {
      return list;
    }
    return list.slice(list.length - 2);
  }

  private resolveOverlayPrimaryLine(seg: TranscriptSegment): string {
    const ellipsis: string = seg.isFinal ? '' : '…';
    const trans: string = (seg.translatedText ?? '').trim();
    if (this.activeCaptionDisplayMode === AiCaptionDisplayMode.TRANSLATED_ONLY && trans.length > 0) {
      return `${seg.speakerName}: ${trans}${ellipsis}`;
    }
    return `${seg.speakerName}: ${seg.text}${ellipsis}`;
  }

  private resolveOverlaySecondaryLine(seg: TranscriptSegment): string {
    if (this.activeCaptionDisplayMode !== AiCaptionDisplayMode.BILINGUAL) {
      return '';
    }
    const trans: string = (seg.translatedText ?? '').trim();
    if (trans.length === 0) {
      return '';
    }
    const ellipsis: string = seg.isFinal ? '' : '…';
    return `${trans}${ellipsis}`;
  }

  @Builder
  private renderRemoteShareVideo() {
    if (this.isShareStagePageActive()) {
      NativeVideoXComponent({
        roomHandle: this.roomHandle,
        participantIdentity: this.meetingState.activeShareParticipantId,
        trackSid: this.meetingState.activeShareTrackSid,
        trackSource: KernelTrackSource.SCREEN_SHARE,
        surfaceComponentId: `cohavora_meeting_remote_share_${this.meetingState.activeShareParticipantId}`,
        mirrorHorizontal: false,
        isSecure: this.meetingState.e2eeEnabled,
        placeholderColor: '#FF0B111A',
        onFrameSizeChanged: (w: number, h: number): void => {
          if (w > 0 && h > 0 && (this.remoteShareFrameWidth !== w || this.remoteShareFrameHeight !== h)) {
            this.remoteShareFrameWidth = w;
            this.remoteShareFrameHeight = h;
          }
        }
      })
      .width('100%')
      .height('100%')
    } else {
      Column()
        .width('100%')
        .height('100%')
        .backgroundColor('#FF0B111A')
    }
  }

  @Builder
  private renderShareOrSpotlightPage() {
    if (this.meetingState.screenShareEnabled) {
      Column({ space: 14 }) {
        Text(MeetingStrings.localSharingStageTitle())
          .fontSize(20)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')

        Text(AppLocale.formatDurationMs(this.shareElapsedMs))
          .fontSize(14)
          .fontColor('#FF2DD4BF')

        if (this.sharePaused || this.meetingState.screenSharePaused) {
          StatusBadgePill({
            text: MeetingStrings.localSharePaused(),
            tone: StatusBadgeTone.WARNING,
            pillTag: CohavoraTestTags.MEETING_SHARE_PAUSED_BANNER
          })
        } else if (!this.meetingState.screenShareCapturedContentVisible) {
          Row({ space: 8 }) {
            Circle({ width: 8, height: 8 })
              .fill('#FFF59E0B')
            Text(MeetingStrings.shareContentHiddenBanner())
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor('#FFFDE68A')
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          .id(CohavoraTestTags.MEETING_SHARE_HIDDEN_BANNER)
          .padding({ left: 12, right: 12, top: 8, bottom: 8 })
          .borderRadius(12)
          .backgroundColor('#33F59E0B')
          .border({ width: 1, color: '#88F59E0B' })
          .constraintSize({ maxWidth: '88%' })
          .onClick(() => {
            this.openActiveShareSheet();
          })
        }

        Row({ space: 10 }) {
          Button(this.sharePaused ? MeetingStrings.sharing() : MeetingStrings.shareConsoleBtn())
            .height(40)
            .fontSize(13)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#28FFFFFF')
            .borderRadius(14)
            .onClick(() => {
              this.onOpenShareConsole();
            })

          Button(MeetingStrings.annotateBtn())
            .height(40)
            .fontSize(13)
            .fontColor('#FF0B111A')
            .backgroundColor('#FF2DD4BF')
            .borderRadius(14)
            .onClick(() => {
              this.annotationOverlayActive = !this.annotationOverlayActive;
            })
        }
      }
      .id(CohavoraTestTags.MEETING_LOCAL_SHARE_STAGE)
      .width('100%')
      .height('100%')
      .justifyContent(FlexAlign.Center)
      .borderRadius(18)
      .backgroundColor('#FF111927')
      .border({ width: 1, color: '#262DD4BF' })
    } else if (this.meetingState.activeShareParticipantId.trim().length > 0) {
      Stack({ alignContent: Alignment.TopStart }) {
        ZoomableShareViewportContainer({
          zoomEnabled: !this.annotationOverlayActive,
          stageTag: CohavoraTestTags.MEETING_SHARE_VIEWPORT,
          contentWidth: this.remoteShareFrameWidth,
          contentHeight: this.remoteShareFrameHeight,
          onTransformChanged: (t: ViewportTransformState) => {
            if (Math.round(t.scale * 10) !== Math.round(this.shareZoomScale * 10)) {
              this.shareZoomScale = t.scale;
            }
          },
          content: () => {
            this.renderRemoteShareVideo();
          }
        })
        .width('100%')
        .height('100%')

        if (this.annotationOverlayActive && this.meetingEngine !== null) {
          ShareAnnotationOverlay({
            roomHandle: this.roomHandle,
            localIdentity: this.meetingState.localIdentity,
            targetStreamId: this.meetingState.activeShareTrackSid.length > 0
              ? this.meetingState.activeShareTrackSid
              : 'screen_share',
            drawMode: this.annotationDrawMode,
            annotationBus: this.meetingEngine.getAnnotationBus(),
            onToggleDrawMode: (nextDraw: boolean) => {
              this.annotationDrawMode = nextDraw;
            },
            onExit: () => {
              this.annotationOverlayActive = false;
            }
          })
          .width('100%')
          .height('100%')
          .hitTestBehavior(this.annotationDrawMode ? HitTestMode.Default : HitTestMode.Transparent)
        }

        Flex({ wrap: FlexWrap.Wrap, alignItems: ItemAlign.Center }) {
          StatusBadgePill({
            text: MeetingStrings.remoteShareTitle(this.findParticipantName(this.meetingState.activeShareParticipantId)),
            tone: StatusBadgeTone.ACCENT,
            pillTag: CohavoraTestTags.MEETING_REMOTE_SHARE_BANNER
          })
          .margin({ right: 6, bottom: 6 })

          StatusBadgePill({
            text: `${this.shareZoomScale.toFixed(1)}x`,
            tone: StatusBadgeTone.NEUTRAL,
            pillTag: CohavoraTestTags.MEETING_SHARE_ZOOM_BADGE
          })
          .margin({ right: 6, bottom: 6 })

          Button(MeetingStrings.rotateBtn())
            .id(CohavoraTestTags.MEETING_ROTATE_BTN)
            .height(28)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#AA111824')
            .borderRadius(999)
            .margin({ right: 6, bottom: 6 })
            .onClick(() => {
              this.onToggleShareOrientation();
            })

          Button(MeetingStrings.annotateBtn())
            .height(28)
            .fontSize(11)
            .fontColor(this.annotationOverlayActive ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.annotationOverlayActive ? '#FF2DD4BF' : '#AA111824')
            .borderRadius(999)
            .margin({ right: 6, bottom: 6 })
            .onClick(() => {
              this.annotationOverlayActive = !this.annotationOverlayActive;
            })
        }
        .width('100%')
        .padding(10)
        .hitTestBehavior(HitTestMode.Transparent)
      }
      .width('100%')
      .height('100%')
      .borderRadius(18)
      .clip(true)
      .backgroundColor('#FF090E16')
    } else {
      Stack({ alignContent: Alignment.Top }) {
        Column({ space: 10 }) {
          MeetingVideoTileV2({
            themeMode: this.themeMode,
            tile: this.resolvePrimarySpotlightParticipant() !== null
              ? this.storeV2.findTile(this.resolvePrimarySpotlightParticipant()!.identity)
              : null,
            roomHandle: this.roomHandle,
            voiceOnlyMode: this.voiceOnlyMode,
            mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
            surfaceActive: this.isShareStagePageActive(),
            isSecure: this.meetingState.e2eeEnabled
          })
          .layoutWeight(1)
          .width('100%')
        }
        .width('100%')
        .height('100%')

        if (this.voiceOnlyMode) {
          StatusBadgePill({
            text: MeetingStrings.voiceModeBanner(),
            tone: StatusBadgeTone.ACCENT
          })
          .margin({ top: 12 })
        }
      }
      .id(CohavoraTestTags.MEETING_STAGE)
      .width('100%')
      .height('100%')
    }
  }

  @Builder
  private renderGridSlot(slot: ParticipantUiState | null, activePage: boolean) {
    MeetingVideoTileV2({
      themeMode: this.themeMode,
      tile: slot !== null ? this.storeV2.findTile(slot.identity) : null,
      roomHandle: this.roomHandle,
      voiceOnlyMode: this.voiceOnlyMode,
      mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
      surfaceActive: activePage,
      isPinned: slot !== null && slot.identity === this.meetingState.pinnedParticipantId,
      isSecure: this.meetingState.e2eeEnabled,
      onDoubleTapTile: (id: string) => {
        this.meetingEngine?.pinParticipant(id);
      }
    })
    .layoutWeight(1)
    .height('100%')
  }

  @Builder
  private renderFourUpGridCard(page: GridPageItem, activePage: boolean) {
    Column({ space: 8 }) {
      if (page.slots.length > 6) {
        Row({ space: 6 }) {
          this.renderGridSlot(page.slots.length > 0 ? page.slots[0] : null, activePage)
          this.renderGridSlot(page.slots.length > 1 ? page.slots[1] : null, activePage)
          this.renderGridSlot(page.slots.length > 2 ? page.slots[2] : null, activePage)
        }
        .width('100%')
        .layoutWeight(1)

        Row({ space: 6 }) {
          this.renderGridSlot(page.slots.length > 3 ? page.slots[3] : null, activePage)
          this.renderGridSlot(page.slots.length > 4 ? page.slots[4] : null, activePage)
          this.renderGridSlot(page.slots.length > 5 ? page.slots[5] : null, activePage)
        }
        .width('100%')
        .layoutWeight(1)

        Row({ space: 6 }) {
          this.renderGridSlot(page.slots.length > 6 ? page.slots[6] : null, activePage)
          this.renderGridSlot(page.slots.length > 7 ? page.slots[7] : null, activePage)
          this.renderGridSlot(page.slots.length > 8 ? page.slots[8] : null, activePage)
        }
        .width('100%')
        .layoutWeight(1)
      } else {
        Row({ space: 8 }) {
          this.renderGridSlot(page.slots.length > 0 ? page.slots[0] : null, activePage)
          if (page.slots.length > 1) {
            this.renderGridSlot(page.slots[1], activePage)
          }
        }
        .width('100%')
        .layoutWeight(1)

        if (page.slots.length > 2) {
          Row({ space: 8 }) {
            this.renderGridSlot(page.slots[2], activePage)
            this.renderGridSlot(page.slots.length > 3 ? page.slots[3] : null, activePage)
          }
          .width('100%')
          .layoutWeight(1)
        }

        if (page.slots.length > 4) {
          Row({ space: 8 }) {
            this.renderGridSlot(page.slots[4], activePage)
            this.renderGridSlot(page.slots.length > 5 ? page.slots[5] : null, activePage)
          }
          .width('100%')
          .layoutWeight(1)
        }
      }
    }
    .width('100%')
    .height('100%')
  }

  @Builder
  private renderVideoGridPage() {
    Column({ space: 8 }) {
      if (this.effectiveVideoLayout() === MeetingVideoLayout.IMMERSIVE_PIP) {
        Stack({ alignContent: Alignment.TopEnd }) {
          MeetingVideoTileV2({
            themeMode: this.themeMode,
            tile: this.resolveImmersivePrimaryParticipant() !== null
              ? this.storeV2.findTile(this.resolveImmersivePrimaryParticipant()!.identity)
              : null,
            roomHandle: this.roomHandle,
            voiceOnlyMode: this.voiceOnlyMode,
            mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
            surfaceActive: this.isGridPageActive(),
            isPinned:
              this.resolveImmersivePrimaryParticipant() !== null &&
              this.resolveImmersivePrimaryParticipant()!.identity === this.meetingState.pinnedParticipantId,
            isSecure: this.meetingState.e2eeEnabled,
            onDoubleTapTile: (id: string) => {
              this.meetingEngine?.pinParticipant(id);
            }
          })
          .width('100%')
          .height('100%')
        }
        .width('100%')
        .layoutWeight(1)
      } else if (this.effectiveVideoLayout() === MeetingVideoLayout.SPEAKER_FOCUS) {
        Column({ space: 8 }) {
          MeetingVideoTileV2({
            themeMode: this.themeMode,
            tile: this.resolvePrimarySpotlightParticipant() !== null
              ? this.storeV2.findTile(this.resolvePrimarySpotlightParticipant()!.identity)
              : null,
            roomHandle: this.roomHandle,
            voiceOnlyMode: this.voiceOnlyMode,
            mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
            surfaceActive: this.isGridPageActive(),
            isPinned:
              this.resolvePrimarySpotlightParticipant() !== null &&
              this.resolvePrimarySpotlightParticipant()!.identity === this.meetingState.pinnedParticipantId,
            isSecure: this.meetingState.e2eeEnabled,
            onDoubleTapTile: (id: string) => {
              this.meetingEngine?.pinParticipant(id);
            }
          })
          .width('100%')
          .layoutWeight(1)

          if (this.resolveSpeakerSecondaryStrip().length > 0) {
            Row({ space: 6 }) {
              if (this.resolveSpeakerSecondaryStrip().length > 0) {
                MeetingVideoTileV2({
                  themeMode: this.themeMode,
                  tile: this.storeV2.findTile(this.resolveSpeakerSecondaryStrip()[0].identity),
                  roomHandle: this.roomHandle,
                  voiceOnlyMode: this.voiceOnlyMode,
                  mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
                  surfaceActive: this.isGridPageActive(),
                  isPinned: this.resolveSpeakerSecondaryStrip()[0].identity === this.meetingState.pinnedParticipantId,
                  isSecure: this.meetingState.e2eeEnabled,
                  onDoubleTapTile: (id: string) => {
                    this.meetingEngine?.pinParticipant(id);
                  }
                })
                .layoutWeight(1)
                .height('100%')
              }
              if (this.resolveSpeakerSecondaryStrip().length > 1) {
                MeetingVideoTileV2({
                  themeMode: this.themeMode,
                  tile: this.storeV2.findTile(this.resolveSpeakerSecondaryStrip()[1].identity),
                  roomHandle: this.roomHandle,
                  voiceOnlyMode: this.voiceOnlyMode,
                  mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
                  surfaceActive: this.isGridPageActive(),
                  isPinned: this.resolveSpeakerSecondaryStrip()[1].identity === this.meetingState.pinnedParticipantId,
                  isSecure: this.meetingState.e2eeEnabled,
                  onDoubleTapTile: (id: string) => {
                    this.meetingEngine?.pinParticipant(id);
                  }
                })
                .layoutWeight(1)
                .height('100%')
              }
              if (this.resolveSpeakerSecondaryStrip().length > 2) {
                MeetingVideoTileV2({
                  themeMode: this.themeMode,
                  tile: this.storeV2.findTile(this.resolveSpeakerSecondaryStrip()[2].identity),
                  roomHandle: this.roomHandle,
                  voiceOnlyMode: this.voiceOnlyMode,
                  mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
                  surfaceActive: this.isGridPageActive(),
                  isPinned: this.resolveSpeakerSecondaryStrip()[2].identity === this.meetingState.pinnedParticipantId,
                  isSecure: this.meetingState.e2eeEnabled,
                  onDoubleTapTile: (id: string) => {
                    this.meetingEngine?.pinParticipant(id);
                  }
                })
                .layoutWeight(1)
                .height('100%')
              }
            }
            .width('100%')
            .height(112)
          }
        }
        .width('100%')
        .layoutWeight(1)
      } else {
        Stack({ alignContent: Alignment.TopEnd }) {
          Swiper() {
            LazyForEach(
              this.gridPagesDataSource,
              (page: GridPageItem) => {
                this.renderFourUpGridCard(page, this.isGridPageActive() && page.pageIndex === this.gridPageIndex)
              },
              (page: GridPageItem) => page.key
            )
          }
          .index(this.gridPageIndex)
          .loop(false)
          .indicator(this.gridPageCount > 1)
          .onChange((idx: number) => {
            this.gridPageIndex = idx;
            this.pushViewportPlan();
          })
          .width('100%')
          .height('100%')

          if (this.gridPageCount > 1) {
            Row({ space: 6 }) {
              Button('<')
                .width(24)
                .height(24)
                .fontSize(11)
                .fontColor('#FFFFFFFF')
                .backgroundColor('#AA111824')
                .borderRadius(12)
                .padding(0)
                .enabled(this.gridPageIndex > 0)
                .onClick(() => {
                  if (this.gridPageIndex > 0) {
                    this.gridPageIndex -= 1;
                    this.pushViewportPlan();
                  }
                })

              Text(MeetingStrings.pageIndicator(this.gridPageIndex + 1, this.gridPageCount))
                .fontSize(10)
                .fontColor('#FFFFFFFF')

              Button('>')
                .width(24)
                .height(24)
                .fontSize(11)
                .fontColor('#FFFFFFFF')
                .backgroundColor('#AA111824')
                .borderRadius(12)
                .padding(0)
                .enabled(this.gridPageIndex + 1 < this.gridPageCount)
                .onClick(() => {
                  if (this.gridPageIndex + 1 < this.gridPageCount) {
                    this.gridPageIndex += 1;
                    this.pushViewportPlan();
                  }
                })
            }
            .padding({ left: 8, right: 8, top: 4, bottom: 4 })
            .margin(8)
            .borderRadius(999)
            .backgroundColor('#990B111A')
          }
        }
        .width('100%')
        .layoutWeight(1)
      }
    }
    .id(CohavoraTestTags.MEETING_STAGE)
    .width('100%')
    .height('100%')
  }

  @Builder
  private renderMoreSheet() {
    Column({ space: 10 }) {
      Text(MeetingStrings.moreSheetTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Scroll() {
        Column({ space: 8 }) {
          Button(MeetingStrings.participantsTile())
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.openSheet(MeetingActiveSheet.PARTICIPANTS);
            })

          Button(MeetingStrings.audioRouteTile())
            .id(CohavoraTestTags.MEETING_MORE_AUDIO_ROUTE_TILE)
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.syncAudioRoutes();
              this.openSheet(MeetingActiveSheet.AUDIO_ROUTE);
            })

          Button(MeetingStrings.shareProtectionTile())
            .id(CohavoraTestTags.MEETING_MORE_SHARE_PROTECTION_TILE)
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.openSheet(MeetingActiveSheet.SHARE_PROTECTION);
            })

          Button(MeetingStrings.shareConsoleTile())
            .id(CohavoraTestTags.MEETING_MORE_SHARE_CONSOLE_TILE)
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.dismissSheet();
              this.onOpenShareConsole();
            })

          Button(MeetingStrings.voiceModeTile(this.voiceOnlyMode))
            .id(CohavoraTestTags.MEETING_VOICE_MODE_TILE)
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(this.voiceOnlyMode ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).text)
            .backgroundColor(this.voiceOnlyMode ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.voiceOnlyMode = !this.voiceOnlyMode;
              this.pushViewportPlan();
              this.dismissSheet();
            })

          Button(MeetingStrings.minutesTile())
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.openSheet(MeetingActiveSheet.MINUTES);
            })

          Button(MeetingStrings.switchCameraTile())
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              if (this.meetingEngine !== null) {
                this.meetingEngine.switchCamera();
              }
              this.dismissSheet();
            })

          Button(MeetingStrings.raiseHandTile(this.meetingState.handRaised))
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              if (this.meetingEngine !== null) {
                this.meetingEngine.sendModerationCommand(
                  this.meetingState.handRaised
                    ? ModerationCommandType.LOWER_HAND
                    : ModerationCommandType.RAISE_HAND,
                  this.meetingState.localIdentity,
                  !this.meetingState.handRaised
                );
              }
              this.dismissSheet();
            })

          Button(
            MeetingStrings.recordingTile(
              this.meetingState.recordingStatus.phase === RecordingPhase.RECORDING ||
                this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
            )
          )
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              if (this.meetingEngine !== null) {
                this.meetingEngine.toggleLocalRecording();
              }
              this.dismissSheet();
            })

          if (
            this.meetingState.recordingStatus.phase === RecordingPhase.RECORDING ||
            this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
          ) {
            Button(MeetingStrings.recordingPauseTile(this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED))
              .width('100%')
              .height(44)
              .fontSize(14)
              .fontColor(paletteForMode(this.themeMode).text)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(14)
              .onClick(() => {
                if (this.meetingEngine !== null) {
                  this.meetingEngine.toggleLocalRecordingPause();
                }
                this.dismissSheet();
              })
          }

          Button(MeetingStrings.exportRecordingTile())
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).accent)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .borderRadius(14)
            .onClick(() => {
              this.dismissSheet();
              this.exportLastRecording();
            })

          Button(MeetingStrings.qosDrawerTitle())
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(14)
            .onClick(() => {
              this.openSheet(MeetingActiveSheet.QOS_DRAWER);
            })

          Button(MeetingStrings.e2eeRecoverTile())
            .id(CohavoraTestTags.MEETING_MORE_E2EE_RECOVER_TILE)
            .width('100%')
            .height(44)
            .fontSize(14)
            .fontColor(paletteForMode(this.themeMode).accent)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .borderRadius(14)
            .onClick(() => {
              this.e2eeRecoveryStatusText = '';
              this.openSheet(MeetingActiveSheet.E2EE_RECOVER);
            })
        }
        .width('100%')
        .padding({ bottom: 16 })
      }
      .layoutWeight(1)
      .scrollBar(BarState.Off)
    }
    .id(CohavoraTestTags.MEETING_MORE_SHEET)
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderAudioRouteSheet() {
    Column({ space: 12 }) {
      Text(MeetingStrings.audioRouteSheetTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      MeetingAudioRoutesRepeatListV2({
        themeMode: this.themeMode,
        routes: this.audioRoutesSnapshot,
        onSelectRoute: (kind: AudioRouteKind) => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.getAudioRouteController().selectRoute(kind);
            this.syncAudioRoutes();
          }
          this.dismissSheet();
        }
      })
    }
    .id(CohavoraTestTags.MEETING_AUDIO_ROUTE_SHEET)
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderE2eeRecoverSheet() {
    Column({ space: 14 }) {
      Text(MeetingStrings.e2eeSheetTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Text(MeetingStrings.e2eeSheetHint())
        .fontSize(12)
        .fontColor(paletteForMode(this.themeMode).textSub)
        .width('100%')

      TextInput({
        placeholder: MeetingStrings.e2eeInputPlaceholder(),
        text: this.e2eeInputPassphrase
      })
        .id(CohavoraTestTags.MEETING_E2EE_KEY_INPUT)
        .height(44)
        .type(InputType.Password)
        .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
        .borderRadius(12)
        .onChange((val: string) => {
          this.e2eeInputPassphrase = val;
        })

      if (this.e2eeRecoveryStatusText.length > 0) {
        Text(this.e2eeRecoveryStatusText)
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).accent)
          .width('100%')
      }

      CohavoraPrimaryButton({
        label: MeetingStrings.e2eeSubmit(),
        btnTag: CohavoraTestTags.MEETING_E2EE_SUBMIT_BTN,
        onAction: () => {
          const key: string = this.e2eeInputPassphrase.trim();
          if (key.length === 0 || this.meetingEngine === null) {
            this.e2eeRecoveryStatusText = MeetingStrings.e2eeFailed();
            return;
          }
          const res: NativeE2eeStatus | null = this.meetingEngine.recoverE2eeWithPassphrase(key);
          this.e2eeRecoveryStatusText = res !== null
            ? `${MeetingStrings.e2eeSuccess()} (epoch ${res.keyEpoch})`
            : MeetingStrings.e2eeFailed();
        }
      })
    }
    .id(CohavoraTestTags.MEETING_E2EE_RECOVER_SHEET)
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderLeaveConfirmSheet() {
    Column({ space: 12 }) {
      Text(MeetingStrings.leaveSheetTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Text(MeetingStrings.leaveSheetSubtitle())
        .fontSize(13)
        .fontColor(paletteForMode(this.themeMode).textSub)
        .width('100%')

      CohavoraOutlineButton({
        label: MeetingStrings.leaveOnly(),
        btnTag: CohavoraTestTags.MEETING_LEAVE_ONLY_BTN,
        onAction: () => {
          this.dismissSheet();
          this.onLeaveCompleted(false);
        }
      })

      if (this.isLocalHost() || this.canHostEndAll) {
        CohavoraPrimaryButton({
          label: MeetingStrings.endForAll(),
          danger: true,
          btnTag: CohavoraTestTags.MEETING_END_ALL_BTN,
          onAction: () => {
            this.dismissSheet();
            this.onLeaveCompleted(true);
          }
        })
      }

      CohavoraOutlineButton({
        label: MeetingStrings.cancel(),
        onAction: () => {
          this.dismissSheet();
        }
      })
    }
    .id(CohavoraTestTags.MEETING_LEAVE_CONFIRM_SHEET)
    .width('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderParticipantsSheet() {
    Column({ space: 12 }) {
      Row({ space: 8 }) {
        Text(`${MeetingStrings.participantsTitle()} (${this.meetingState.participants.length})`)
          .fontSize(18)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)

        if (this.isLocalHost() && this.meetingEngine !== null) {
          Button(this.meetingState.allMutedByHost ? MeetingStrings.unmuteAll() : MeetingStrings.muteAll())
            .height(32)
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).onAccent)
            .backgroundColor(paletteForMode(this.themeMode).accent)
            .borderRadius(999)
            .onClick(() => {
              if (this.meetingEngine !== null) {
                this.meetingEngine.sendModerationCommand(
                  this.meetingState.allMutedByHost
                    ? ModerationCommandType.UNMUTE_ALL
                    : ModerationCommandType.MUTE_ALL,
                  '',
                  !this.meetingState.allMutedByHost
                );
              }
            })
        }
      }
      .width('100%')

      MeetingParticipantsRepeatListV2({
        themeMode: this.themeMode,
        storeV2: this.v2CompatStoreRef !== null ? this.v2CompatStoreRef : this.storeV2,
        localIsHost: this.isLocalHost(),
        onMuteParticipant: (targetId: string) => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.sendModerationCommand(ModerationCommandType.MUTE_PARTICIPANT, targetId, true);
          }
        },
        onSpotlightParticipant: (targetId: string) => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.sendModerationCommand(ModerationCommandType.SPOTLIGHT, targetId, true);
          }
        },
        onRemoveParticipant: (targetId: string) => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.sendModerationCommand(ModerationCommandType.REMOVE_PARTICIPANT, targetId, true);
          }
          this.onRemoveParticipantRest(targetId);
        }
      })
    }
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderChatSheet() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Text(MeetingStrings.chatTitle())
          .fontSize(18)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)

        Button(
          MeetingStrings.chatRecipientPrefix(
            this.selectedChatRecipientId.length === 0
              ? MeetingStrings.chatEveryoneOption()
              : this.findParticipantName(this.selectedChatRecipientId)
          )
        )
          .height(30)
          .fontSize(11)
          .fontColor(
            this.selectedChatRecipientId.length > 0
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).accent
          )
          .backgroundColor(
            this.selectedChatRecipientId.length > 0
              ? paletteForMode(this.themeMode).accent
              : paletteForMode(this.themeMode).accentSoft
          )
          .borderRadius(999)
          .onClick(() => {
            this.chatRecipientPickerOpen = !this.chatRecipientPickerOpen;
          })
      }
      .width('100%')

      if (this.chatRecipientPickerOpen) {
        List({ space: 4 }) {
          LazyForEach(
            this.chatRecipientDataSource,
            (opt: ChatRecipientOption) => {
              ListItem() {
                ChatRecipientRowDelegate({
                  identity: opt.identity,
                  label: opt.label,
                  selected: opt.selected,
                  onSelect: (chosenId: string) => {
                    this.selectedChatRecipientId = chosenId;
                    this.chatRecipientPickerOpen = false;
                    this.syncChatRecipients(this.meetingState.participants);
                  }
                })
                .reuseId('chat_recipient_row')
              }
            },
            (opt: ChatRecipientOption) => `${opt.identity}_${opt.selected}`
          )
        }
        .width('100%')
        .height(140)
        .cachedCount(4)
      }

      if (this.meetingState.chatMessages.length === 0) {
        Column() {
          Text(MeetingStrings.chatEmpty())
            .fontSize(13)
            .fontColor(paletteForMode(this.themeMode).textMuted)
        }
        .width('100%')
        .layoutWeight(1)
        .justifyContent(FlexAlign.Center)
      } else {
        MeetingChatRepeatListV2({
          themeMode: this.themeMode,
          messages: this.meetingState.chatMessages,
          onRecall: (mid: string) => {
            this.meetingEngine?.recallChatMessage(mid);
          },
          onPreviewAttachment: (uri: string, name: string, mime: string) => {
            this.previewChatAttachment(uri, name, mime);
          },
          onSaveAttachment: (uri: string, name: string) => {
            this.saveChatAttachment(uri, name);
          }
        })
      }

      Row({ space: 8 }) {
        Button(MeetingStrings.attachFile())
          .height(40)
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).accent)
          .backgroundColor(paletteForMode(this.themeMode).accentSoft)
          .borderRadius(12)
          .onClick(() => {
            this.pickAndSendAttachment();
          })

        TextInput({
          placeholder: MeetingStrings.chatInputPlaceholder(),
          text: this.chatInputText
        })
          .layoutWeight(1)
          .height(40)
          .fontSize(14)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(12)
          .onChange((val: string) => {
            this.chatInputText = val;
          })

        Button(MeetingStrings.send())
          .height(40)
          .fontSize(13)
          .fontColor(paletteForMode(this.themeMode).onAccent)
          .backgroundColor(paletteForMode(this.themeMode).accent)
          .borderRadius(12)
          .onClick(() => {
            const trimmed: string = this.chatInputText.trim();
            if (trimmed.length > 0 && this.meetingEngine !== null) {
              this.meetingEngine.sendChatMessage(trimmed, null, this.selectedChatRecipientId);
              this.chatInputText = '';
            }
          })
      }
      .width('100%')
      .padding({ bottom: 8 })
    }
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  @Builder
  private renderCaptionDisplayModeChip(mode: AiCaptionDisplayMode, label: string) {
    Button(label)
      .layoutWeight(1)
      .height(26)
      .fontSize(11)
      .fontWeight(this.activeCaptionDisplayMode === mode ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(
        this.activeCaptionDisplayMode === mode
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).textSub
      )
      .backgroundColor(
        this.activeCaptionDisplayMode === mode
          ? paletteForMode(this.themeMode).accent
          : Color.Transparent
      )
      .borderRadius(999)
      .padding({ left: 6, right: 6 })
      .onClick(() => {
        this.activeCaptionDisplayMode = mode;
        this.onChangeCaptionDisplayMode?.(mode);
      })
  }

  @Builder
  private renderCaptionsToggleButton(forcePrimary: boolean, expandWidth: boolean) {
    Button(MeetingStrings.captionsToggle(this.meetingState.captionSettings.enabled))
      .layoutWeight(expandWidth ? 1 : 0)
      .height(32)
      .fontSize(expandWidth ? 11.5 : 11)
      .fontWeight(forcePrimary ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(
        forcePrimary || this.meetingState.captionSettings.enabled
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).text
      )
      .backgroundColor(
        forcePrimary || this.meetingState.captionSettings.enabled
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surfaceAlt
      )
      .border({
        width: forcePrimary || this.meetingState.captionSettings.enabled ? 0 : 1,
        color: paletteForMode(this.themeMode).border
      })
      .borderRadius(999)
      .onClick(() => {
        if (this.meetingEngine !== null) {
          const lang: 'zh' | 'en' = this.meetingState.captionSettings.sourceLanguage === 'en' ? 'en' : 'zh';
          this.meetingEngine.setCaptionsEnabled(!this.meetingState.captionSettings.enabled, lang);
        }
      })
  }

  @Builder
  private renderRoomAgentActionButton(forcePrimary: boolean, expandWidth: boolean) {
    Button(MeetingStrings.roomAgentBtn(this.speechMode))
      .layoutWeight(expandWidth ? 1 : 0)
      .height(32)
      .fontSize(expandWidth ? 11.5 : 11)
      .fontWeight(forcePrimary ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(
        this.speechMode === MeetingSpeechMode.CONFLICT
          ? '#FFFFFFFF'
          : (forcePrimary ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).text)
      )
      .backgroundColor(
        this.speechMode === MeetingSpeechMode.CONFLICT
          ? paletteForMode(this.themeMode).warning
          : (forcePrimary ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).surfaceAlt)
      )
      .border({
        width: forcePrimary || this.speechMode === MeetingSpeechMode.CONFLICT ? 0 : 1,
        color: paletteForMode(this.themeMode).border
      })
      .borderRadius(999)
      .onClick(() => {
        this.openRoomAgentConfirmForm();
      })
  }

  @Builder
  private renderTranslationToggleButton() {
    Button(
      MeetingStrings.translationToggle(
        this.meetingState.captionSettings.translationEnabled,
        this.meetingState.captionSettings.targetLanguage
      )
    )
      .height(32)
      .fontSize(11)
      .fontColor(
        this.meetingState.captionSettings.translationEnabled
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).text
      )
      .backgroundColor(
        this.meetingState.captionSettings.translationEnabled
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surfaceAlt
      )
      .border({
        width: this.meetingState.captionSettings.translationEnabled ? 0 : 1,
        color: paletteForMode(this.themeMode).border
      })
      .borderRadius(999)
      .onClick(() => {
        if (this.meetingEngine !== null) {
          const target: string = this.userSettings.copilotTranslateTargetLang.trim().length > 0
            ? this.userSettings.copilotTranslateTargetLang.trim()
            : 'zh-CN';
          this.meetingEngine.setTranslationEnabled(
            !this.meetingState.captionSettings.translationEnabled,
            target
          );
        }
      })
  }

  @Builder
  private renderRoomAgentConfirmCard() {
    Column({ space: 10 }) {
      Text(AppStrings.get('room_agent_confirm_title'))
        .fontSize(13)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Text(
        this.speechMode === MeetingSpeechMode.CONFLICT
          ? (this.appLangCode === 'en'
              ? 'Another room caption agent is active. Confirming will take over room captions.'
              : '房间内已有字幕代理在运行，确认后将接管房间共享字幕代理。')
          : (this.appLangCode === 'en'
              ? 'Start shared room caption agent to publish live captions across participants.'
              : '开启共享房间字幕代理，为参会成员统一协调并下发实时字幕。')
      )
        .fontSize(11.5)
        .lineHeight(16)
        .fontColor(paletteForMode(this.themeMode).textSub)
        .width('100%')

      Row({ space: 8 }) {
        Text(AppStrings.get('room_agent_confirm_translate_toggle'))
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)

        Toggle({ type: ToggleType.Switch, isOn: this.agentTranslateEnabled })
          .selectedColor(paletteForMode(this.themeMode).accent)
          .onChange((isOn: boolean) => {
            this.agentTranslateEnabled = isOn;
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
      .onClick(() => {
        this.agentTranslateEnabled = !this.agentTranslateEnabled;
      })

      if (this.agentTranslateEnabled) {
        Column({ space: 6 }) {
          Text(AppStrings.get('room_agent_confirm_target_lang'))
            .fontSize(11.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .width('100%')

          Scroll() {
            Row({ space: 6 }) {
              Repeat<RoomAgentLanguageOption>(this.roomAgentLanguageOptions())
                .each((ri: RepeatItem<RoomAgentLanguageOption>) => {
                  Button(ri.item.label)
                    .height(28)
                    .fontSize(11.5)
                    .fontWeight(this.agentTargetLang === ri.item.code ? FontWeight.Bold : FontWeight.Medium)
                    .fontColor(
                      this.agentTargetLang === ri.item.code
                        ? paletteForMode(this.themeMode).onAccent
                        : paletteForMode(this.themeMode).text
                    )
                    .backgroundColor(
                      this.agentTargetLang === ri.item.code
                        ? paletteForMode(this.themeMode).accent
                        : paletteForMode(this.themeMode).surface
                    )
                    .border({
                      width: 1,
                      color: this.agentTargetLang === ri.item.code
                        ? paletteForMode(this.themeMode).accent
                        : paletteForMode(this.themeMode).border
                    })
                    .borderRadius(999)
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.agentTargetLang = ri.item.code;
                    })
                })
                .key((opt: RoomAgentLanguageOption) =>
                  `${opt.code}_${opt.label}_${this.agentTargetLang === opt.code ? 1 : 0}`
                )
            }
          }
          .scrollable(ScrollDirection.Horizontal)
          .scrollBar(BarState.Off)
          .width('100%')
        }
        .width('100%')

        Column({ space: 8 }) {
          Row({ space: 8 }) {
            Text(AppStrings.get('room_agent_confirm_override_toggle'))
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).accent)
              .layoutWeight(1)
            Text(this.agentOverrideExpanded ? '▾' : '▸')
              .fontSize(14)
              .fontColor(paletteForMode(this.themeMode).accent)
          }
          .width('100%')
          .padding({ left: 10, right: 10, top: 7, bottom: 7 })
          .borderRadius(10)
          .backgroundColor(paletteForMode(this.themeMode).surface)
          .border({ width: 1, color: paletteForMode(this.themeMode).border })
          .alignItems(VerticalAlign.Center)
          .onClick(() => {
            this.agentOverrideExpanded = !this.agentOverrideExpanded;
          })

          if (this.agentOverrideExpanded) {
            Column({ space: 6 }) {
              Text(this.appLangCode === 'en' ? 'Translation Endpoint' : '翻译接口地址 (Endpoint)')
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              TextInput({
                text: this.agentOverrideEndpoint,
                placeholder: 'https://api.openai.com/v1'
              })
                .width('100%')
                .height(38)
                .fontSize(12.5)
                .borderRadius(10)
                .backgroundColor(paletteForMode(this.themeMode).surface)
                .fontColor(paletteForMode(this.themeMode).text)
                .onChange((val: string) => {
                  this.agentOverrideEndpoint = val.slice(0, 2048);
                })

              Text(this.appLangCode === 'en' ? 'Translation Model' : '翻译模型 (Model)')
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              TextInput({
                text: this.agentOverrideModel,
                placeholder: 'gpt-4o-mini'
              })
                .width('100%')
                .height(38)
                .fontSize(12.5)
                .borderRadius(10)
                .backgroundColor(paletteForMode(this.themeMode).surface)
                .fontColor(paletteForMode(this.themeMode).text)
                .onChange((val: string) => {
                  this.agentOverrideModel = val.slice(0, 160);
                })

              Text(this.appLangCode === 'en' ? 'API Key (session only)' : 'API 密钥（仅本场临时生效）')
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              Row({ space: 6 }) {
                TextInput({
                  text: this.agentOverrideKey,
                  placeholder: this.isAgentOverrideLoopbackEndpoint()
                    ? (this.appLangCode === 'en' ? 'Optional for local loopback' : '本地回环服务可留空')
                    : 'sk-...'
                })
                  .layoutWeight(1)
                  .height(38)
                  .fontSize(12.5)
                  .type(this.agentOverrideKeyVisible ? InputType.Normal : InputType.Password)
                  .showPasswordIcon(false)
                  .borderRadius(10)
                  .backgroundColor(paletteForMode(this.themeMode).surface)
                  .fontColor(paletteForMode(this.themeMode).text)
                  .onChange((val: string) => {
                    this.agentOverrideKey = val.slice(0, 4096);
                  })

                Button(
                  this.agentOverrideKeyVisible
                    ? (this.appLangCode === 'en' ? 'Hide' : '隐藏')
                    : (this.appLangCode === 'en' ? 'Show' : '显示')
                )
                  .height(34)
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).textSub)
                  .backgroundColor(paletteForMode(this.themeMode).surface)
                  .border({ width: 1, color: paletteForMode(this.themeMode).border })
                  .borderRadius(10)
                  .onClick(() => {
                    this.agentOverrideKeyVisible = !this.agentOverrideKeyVisible;
                  })
              }
              .width('100%')

              Text(this.appLangCode === 'en' ? 'Translation System Prompt' : '翻译系统提示词 (SystemPrompt)')
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              TextArea({
                text: this.agentOverrideSystemPrompt,
                placeholder: this.appLangCode === 'en'
                  ? 'Optional custom prompt ({target_language} supported)'
                  : '可选自定义提示词（支持 {target_language} 占位符）'
              })
                .width('100%')
                .height(64)
                .fontSize(12)
                .borderRadius(10)
                .backgroundColor(paletteForMode(this.themeMode).surface)
                .fontColor(paletteForMode(this.themeMode).text)
                .onChange((val: string) => {
                  this.agentOverrideSystemPrompt = val.slice(0, 4096);
                })

              if (!this.canConfirmRoomAgentStart()) {
                Text(
                  this.appLangCode === 'en'
                    ? 'Provide a valid HTTPS/loopback endpoint, model, and API key (optional on loopback).'
                    : '请填写有效的 HTTPS/回环接口地址、模型名称与 API 密钥（本地回环可留空）。'
                )
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).danger)
                  .width('100%')
              }
            }
            .width('100%')
            .padding({ top: 2 })
          }
        }
        .width('100%')
      }

      Row({ space: 8 }) {
        Button(AppStrings.get('action_cancel'))
          .layoutWeight(1)
          .height(36)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surface)
          .border({ width: 1, color: paletteForMode(this.themeMode).border })
          .borderRadius(12)
          .onClick(() => {
            this.cancelRoomAgentConfirmForm();
          })

        Button(AppStrings.get('room_agent_confirm_start_btn'))
          .layoutWeight(1)
          .height(36)
          .fontSize(12.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).onAccent)
          .backgroundColor(paletteForMode(this.themeMode).accent)
          .borderRadius(12)
          .enabled(this.canConfirmRoomAgentStart())
          .opacity(this.canConfirmRoomAgentStart() ? 1.0 : 0.5)
          .onClick(() => {
            this.submitRoomAgentConfirm();
          })
      }
      .width('100%')
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
    .border({ width: 1, color: paletteForMode(this.themeMode).accent })
  }

  @Builder
  private renderMinutesSheet() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Button(MeetingStrings.tabAiCopilot())
          .id(CohavoraTestTags.MEETING_COPILOT_TAB_ASSISTANT)
          .layoutWeight(1)
          .height(34)
          .fontSize(12.5)
          .fontWeight(this.minutesSheetTab === 'copilot' ? FontWeight.Bold : FontWeight.Normal)
          .fontColor(
            this.minutesSheetTab === 'copilot'
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).text
          )
          .backgroundColor(
            this.minutesSheetTab === 'copilot'
              ? paletteForMode(this.themeMode).accent
              : paletteForMode(this.themeMode).surfaceAlt
          )
          .borderRadius(999)
          .onClick(() => {
            this.minutesSheetTab = 'copilot';
          })

        Button(MeetingStrings.tabCaptionsMinutes())
          .id(CohavoraTestTags.MEETING_COPILOT_TAB_MINUTES)
          .layoutWeight(1)
          .height(34)
          .fontSize(12.5)
          .fontWeight(this.minutesSheetTab === 'minutes' ? FontWeight.Bold : FontWeight.Normal)
          .fontColor(
            this.minutesSheetTab === 'minutes'
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).text
          )
          .backgroundColor(
            this.minutesSheetTab === 'minutes'
              ? paletteForMode(this.themeMode).accent
              : paletteForMode(this.themeMode).surfaceAlt
          )
          .borderRadius(999)
          .onClick(() => {
            this.minutesSheetTab = 'minutes';
          })
      }
      .width('100%')

      if (this.minutesSheetTab === 'minutes') {
        if (this.meetingState.e2eeEnabled) {
          Row({ space: 6 }) {
            this.renderCaptionsToggleButton(false, true)
          }
          .width('100%')
        } else if (
          this.speechMode === MeetingSpeechMode.ROOM_AGENT ||
          this.speechMode === MeetingSpeechMode.STARTING
        ) {
          Row({ space: 6 }) {
            this.renderCaptionsToggleButton(false, false)

            Button(MeetingStrings.roomAgentBtn(this.speechMode))
              .height(32)
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).onAccent)
              .backgroundColor(paletteForMode(this.themeMode).accent)
              .borderRadius(999)
              .enabled(false)

            this.renderTranslationToggleButton()
          }
          .width('100%')
        } else {
          Column({ space: 6 }) {
            Row({ space: 8 }) {
              Text(
                this.preferRoomAgentTranslationMode()
                  ? AppStrings.get('room_agent_confirm_mode_prefer')
                  : AppStrings.get('room_agent_confirm_mode_local')
              )
                .fontSize(11)
                .lineHeight(15)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .layoutWeight(1)

              if (this.preferRoomAgentTranslationMode()) {
                StatusBadgePill({
                  text: this.appLangCode === 'en' ? 'Recommended' : '优先推荐',
                  tone: StatusBadgeTone.ACCENT
                })
              }
            }
            .width('100%')
            .padding({ left: 10, right: 10, top: 7, bottom: 7 })
            .borderRadius(12)
            .backgroundColor(
              this.preferRoomAgentTranslationMode()
                ? paletteForMode(this.themeMode).surfaceTonal
                : paletteForMode(this.themeMode).surfaceAlt
            )
            .border({
              width: 1,
              color: this.preferRoomAgentTranslationMode()
                ? paletteForMode(this.themeMode).accent
                : paletteForMode(this.themeMode).border
            })
            .alignItems(VerticalAlign.Center)

            if (this.preferRoomAgentTranslationMode()) {
              Row({ space: 6 }) {
                this.renderRoomAgentActionButton(true, true)
                this.renderCaptionsToggleButton(false, false)
                this.renderTranslationToggleButton()
              }
              .width('100%')
            } else {
              Row({ space: 6 }) {
                this.renderCaptionsToggleButton(true, true)
                this.renderRoomAgentActionButton(false, false)
                this.renderTranslationToggleButton()
              }
              .width('100%')
            }
          }
          .width('100%')
        }

        Row({ space: 4 }) {
          Text(MeetingStrings.captionDisplayLabel())
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .padding({ left: 6, right: 4 })

          this.renderCaptionDisplayModeChip(
            AiCaptionDisplayMode.BILINGUAL,
            MeetingStrings.captionModeBilingual()
          )
          this.renderCaptionDisplayModeChip(
            AiCaptionDisplayMode.TRANSLATED_ONLY,
            MeetingStrings.captionModeTranslatedOnly()
          )
          this.renderCaptionDisplayModeChip(
            AiCaptionDisplayMode.ORIGINAL_ONLY,
            MeetingStrings.captionModeOriginalOnly()
          )
        }
        .width('100%')
        .padding(3)
        .borderRadius(999)
        .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

        if (
          (!this.resolvedCopilotEndpointConfigured() && !this.meetingState.e2eeEnabled && this.onOpenAiSettings !== undefined) ||
          this.speechStatusText.length > 0 ||
          this.confirmRoomAgent ||
          this.isMinutesGenerating() ||
          this.resolvedMinutesErrorText().length > 0 ||
          this.resolvedMinutesSourceBadgeText().length > 0 ||
          this.generatedMinutes !== null
        ) {
          Scroll() {
            Column({ space: 8 }) {
              if (!this.resolvedCopilotEndpointConfigured() && !this.meetingState.e2eeEnabled && this.onOpenAiSettings !== undefined) {
                Row({ space: 8 }) {
                  Text(MeetingStrings.aiNotConfiguredGuide())
                    .fontSize(11.5)
                    .fontColor(paletteForMode(this.themeMode).textSub)
                    .layoutWeight(1)
                    .maxLines(2)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })

                  Button(MeetingStrings.openAiSettingsBtn())
                    .height(26)
                    .fontSize(11)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(paletteForMode(this.themeMode).accent)
                    .backgroundColor(paletteForMode(this.themeMode).accentSoft)
                    .borderRadius(999)
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.dismissSheet();
                      this.onOpenAiSettings?.('config');
                    })
                }
                .width('100%')
                .padding({ left: 10, right: 10, top: 7, bottom: 7 })
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
                .border({ width: 1, color: paletteForMode(this.themeMode).border })
              }

              if (this.speechStatusText.length > 0) {
                Text(this.speechStatusText)
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).textSub)
                  .width('100%')
              }

              if (this.confirmRoomAgent && !this.meetingState.e2eeEnabled) {
                this.renderRoomAgentConfirmCard()
              }

              if (this.isMinutesGenerating()) {
                Row({ space: 8 }) {
                  LoadingProgress()
                    .width(16)
                    .height(16)
                    .color(paletteForMode(this.themeMode).accent)

                  Text(MeetingStrings.generatingMinutes())
                    .fontSize(12)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(paletteForMode(this.themeMode).text)
                    .layoutWeight(1)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })

                  Button(AppStrings.get('minutes_cancel_btn'))
                    .height(28)
                    .fontSize(11.5)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(paletteForMode(this.themeMode).danger)
                    .backgroundColor(paletteForMode(this.themeMode).surface)
                    .border({ width: 1, color: paletteForMode(this.themeMode).danger })
                    .borderRadius(999)
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.handleCancelAiMinutes();
                    })
                }
                .width('100%')
                .padding({ left: 12, right: 10, top: 8, bottom: 8 })
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).accentSoft)
                .border({ width: 1, color: paletteForMode(this.themeMode).accent })
                .alignItems(VerticalAlign.Center)
              }

              if (this.resolvedMinutesErrorText().length > 0) {
                Row({ space: 8 }) {
                  Column()
                    .width(6)
                    .height(6)
                    .borderRadius(3)
                    .backgroundColor(paletteForMode(this.themeMode).isDark ? '#FFFB923C' : '#FFD9480F')
                    .margin({ top: 5 })

                  Text(this.resolvedMinutesErrorText())
                    .fontSize(11.5)
                    .lineHeight(16)
                    .fontColor(paletteForMode(this.themeMode).isDark ? '#FFFB923C' : '#FFD9480F')
                    .layoutWeight(1)
                }
                .width('100%')
                .padding({ left: 12, right: 12, top: 8, bottom: 8 })
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).isDark ? '#24FB923C' : '#FFFFF1EB')
                .border({
                  width: 1,
                  color: paletteForMode(this.themeMode).isDark ? '#70FB923C' : '#66EA580C'
                })
                .alignItems(VerticalAlign.Top)
              }

              if (this.generatedMinutes === null && this.resolvedMinutesSourceBadgeText().length > 0) {
                Row({ space: 8 }) {
                  Text(MeetingStrings.minutesSummaryLabel())
                    .fontSize(12)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(paletteForMode(this.themeMode).accent)
                    .layoutWeight(1)

                  StatusBadgePill({
                    text: this.resolvedMinutesSourceBadgeText(),
                    tone: this.resolvedMinutesSourceBadgeTone()
                  })
                }
                .width('100%')
                .padding({ left: 12, right: 12, top: 8, bottom: 8 })
                .borderRadius(14)
                .backgroundColor(paletteForMode(this.themeMode).surfaceTonal)
                .alignItems(VerticalAlign.Center)
              }

              if (this.generatedMinutes !== null) {
                Column({ space: 6 }) {
                  Row({ space: 8 }) {
                    Text(MeetingStrings.minutesSummaryLabel())
                      .fontSize(12)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(paletteForMode(this.themeMode).accent)
                      .layoutWeight(1)

                    if (this.resolvedMinutesSourceBadgeText().length > 0) {
                      StatusBadgePill({
                        text: this.resolvedMinutesSourceBadgeText(),
                        tone: this.resolvedMinutesSourceBadgeTone()
                      })
                    }
                  }
                  .width('100%')
                  .alignItems(VerticalAlign.Center)

                  Text(this.generatedMinutes.summary)
                    .fontSize(12.5)
                    .fontColor(paletteForMode(this.themeMode).text)
                    .width('100%')

                  if (this.generatedMinutes.keyPoints.length > 0) {
                    Text(MeetingStrings.minutesKeyPointsLabel())
                      .fontSize(12)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(paletteForMode(this.themeMode).accent)
                      .width('100%')
                    Text(this.formatBulletListText(this.generatedMinutes.keyPoints))
                      .fontSize(12)
                      .fontColor(paletteForMode(this.themeMode).text)
                      .width('100%')
                  }

                  if (this.generatedMinutes.decisions.length > 0) {
                    Text(MeetingStrings.minutesDecisionsLabel())
                      .fontSize(12)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(paletteForMode(this.themeMode).accent)
                      .width('100%')
                    Text(this.formatBulletListText(this.generatedMinutes.decisions))
                      .fontSize(12)
                      .fontColor(paletteForMode(this.themeMode).text)
                      .width('100%')
                  }

                  if (
                    this.resolvedStructuredActionItems().length > 0 ||
                    this.generatedMinutes.actionItems.length > 0
                  ) {
                    Text(MeetingStrings.minutesActionsLabel())
                      .fontSize(12)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(paletteForMode(this.themeMode).accent)
                      .width('100%')

                    if (this.resolvedStructuredActionItems().length > 0) {
                      Column({ space: 6 }) {
                        Repeat<CopilotActionItemUi>(this.resolvedStructuredActionItems())
                          .each((ri: RepeatItem<CopilotActionItemUi>) => {
                            Row({ space: 8 }) {
                              if (ri.item.owner.trim().length > 0) {
                                Text(ri.item.owner.trim())
                                  .fontSize(11)
                                  .fontWeight(FontWeight.Medium)
                                  .fontColor(paletteForMode(this.themeMode).accent)
                                  .padding({ left: 8, right: 8, top: 3, bottom: 3 })
                                  .borderRadius(999)
                                  .backgroundColor(paletteForMode(this.themeMode).accentSoft)
                                  .maxLines(1)
                                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                                  .constraintSize({ maxWidth: 112 })
                              }
                              Text(ri.item.task)
                                .fontSize(12)
                                .lineHeight(17)
                                .fontColor(paletteForMode(this.themeMode).text)
                                .layoutWeight(1)
                            }
                            .width('100%')
                            .padding({ left: 10, right: 10, top: 8, bottom: 8 })
                            .borderRadius(10)
                            .backgroundColor(paletteForMode(this.themeMode).surface)
                            .border({ width: 1, color: paletteForMode(this.themeMode).border })
                            .alignItems(VerticalAlign.Top)
                          })
                          .key((item: CopilotActionItemUi, idx: number) => `${idx}_${item.owner}_${item.task}`)
                      }
                      .width('100%')
                    } else {
                      Text(this.formatBulletListText(this.generatedMinutes.actionItems))
                        .fontSize(12)
                        .fontColor(paletteForMode(this.themeMode).text)
                        .width('100%')
                    }
                  }
                }
                .width('100%')
                .padding(12)
                .borderRadius(14)
                .backgroundColor(paletteForMode(this.themeMode).surfaceTonal)
              }
            }
            .width('100%')
          }
          .width('100%')
          .scrollBar(BarState.Auto)
          .constraintSize({
            maxHeight: this.meetingState.transcripts.length === 0
              ? '62%'
              : (this.confirmRoomAgent ? '56%' : '42%')
          })
        }

        if (this.meetingState.transcripts.length === 0) {
          Column() {
            Text(MeetingStrings.transcriptsEmpty())
              .fontSize(13)
              .fontColor(paletteForMode(this.themeMode).textMuted)
          }
          .width('100%')
          .layoutWeight(1)
          .justifyContent(FlexAlign.Center)
        } else {
          MeetingTranscriptsRepeatListV2({
            themeMode: this.themeMode,
            segments: this.meetingState.transcripts,
            captionDisplayMode: this.activeCaptionDisplayMode
          })
        }

        Row({ space: 8 }) {
          CohavoraPrimaryButton({
            label: this.isMinutesGenerating() ? MeetingStrings.generatingMinutes() : MeetingStrings.generateMinutes(),
            loading: this.isMinutesGenerating(),
            onAction: () => {
              this.runAiMinutes();
            }
          })
          .layoutWeight(1)

          if (this.generatedMinutes !== null) {
            CohavoraOutlineButton({
              label: MeetingStrings.exportMinutesMdBtn(),
              onAction: () => {
                this.exportGeneratedMinutesMarkdown();
              }
            })
            .layoutWeight(1)
          }
        }
        .width('100%')
      } else {
        Column() {
          CopilotChatPanel({
            themeMode: this.themeMode,
            appLangCode: this.appLangCode,
            messages: this.copilotMessages,
            conversationState: this.resolvedCopilotConversationState(),
            inMeeting: true,
            e2eeEnabled: this.meetingState.e2eeEnabled,
            endpointConfigured: this.resolvedCopilotEndpointConfigured(),
            slashCommands: this.copilotSlashCommands,
            quickPromptHints: this.copilotQuickPromptHints,
            title: MeetingStrings.copilotPanelTitle(),
            blockedReason: '',
            busy: this.copilotBusy || this.copilotConversationState.streaming,
            profileSummary: this.copilotProfileSummary,
            pendingImages: this.copilotPendingImages,
            voiceTarget: VoiceInputTarget.MEETING,
            voiceInputState: this.voiceInputState,
            onClose: () => {
              this.dismissSheet();
            },
            onSend: (text: string, chips: Array<CopilotContextChipKind>) => {
              if (this.onSendCopilotPrompt !== undefined) {
                this.onSendCopilotPrompt(text, chips);
              } else {
                this.onAskCopilot(text);
              }
            },
            onStop: () => {
              this.onCancelCopilot();
            },
            onConfirmAction: (actionId: string) => {
              this.onConfirmCopilotAction(actionId);
            },
            onRejectAction: (actionId: string) => {
              this.onRejectCopilotAction(actionId);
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
              this.onClearCopilot();
            },
            onExportMarkdown: () => {
              if (this.onExportCopilotMarkdown !== undefined) {
                this.onExportCopilotMarkdown();
              } else {
                this.exportCopilotConversationFallback();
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
            onOpenAiSettings: () => {
              this.dismissSheet();
              this.onOpenAiSettings?.('config');
            },
            onOpenVoiceSettings: () => {
              this.dismissSheet();
              this.onOpenAiSettings?.('speech', 'ai_voice_input');
            }
          })
        }
        .width('100%')
        .layoutWeight(1)
      }
    }
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  private resolvePendingSheetDismiss(): void {
    if (this.pendingSheetDismissTimerId >= 0) {
      clearTimeout(this.pendingSheetDismissTimerId);
      this.pendingSheetDismissTimerId = -1;
    }
    const resolve = this.pendingSheetDismissResolve;
    this.pendingSheetDismissResolve = null;
    resolve?.();
  }

  @Builder
  private renderQosDrawerTabChip(tab: QosDrawerTab, label: string) {
    Button(label)
      .layoutWeight(1)
      .height(34)
      .fontSize(12)
      .fontWeight(this.qosDrawerTab === tab ? FontWeight.Bold : FontWeight.Normal)
      .fontColor(
        this.qosDrawerTab === tab
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).textSub
      )
      .backgroundColor(
        this.qosDrawerTab === tab
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surfaceAlt
      )
      .borderRadius(999)
      .onClick(() => {
        this.qosDrawerTab = tab;
        if (tab === QosDrawerTab.OVERVIEW) {
          setTimeout(() => {
            this.drawQosSparkline();
          }, 50);
        }
      })
  }

  @Builder
  private renderQosMetricRow(label: string, val: string) {
    Row({ space: 8 }) {
      Text(label)
        .fontSize(12)
        .fontColor(paletteForMode(this.themeMode).textSub)
        .layoutWeight(1)
      Text(val)
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
    }
    .width('100%')
    .padding({ top: 6, bottom: 6 })
  }

  @Builder
  private renderQosDrawerSheet() {
    Column({ space: 12 }) {
      Text(MeetingStrings.qosDrawerTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Row({ space: 6 }) {
        this.renderQosDrawerTabChip(QosDrawerTab.OVERVIEW, MeetingStrings.qosTabOverview())
        this.renderQosDrawerTabChip(QosDrawerTab.VIDEO, MeetingStrings.qosTabVideo())
        this.renderQosDrawerTabChip(QosDrawerTab.AUDIO, MeetingStrings.qosTabAudio())
        this.renderQosDrawerTabChip(QosDrawerTab.DIAGNOSTICS, MeetingStrings.qosTabDiagnostics())
      }
      .width('100%')

      Scroll() {
        Column({ space: 10 }) {
          if (this.qosDrawerTab === QosDrawerTab.OVERVIEW) {
            Text(MeetingStrings.qosTrendHeader())
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).textSub)
              .width('100%')

            Canvas(this.qosCanvasCtx)
              .width('100%')
              .height(130)
              .borderRadius(12)
              .onReady(() => {
                this.drawQosSparkline();
              })
              .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
                this.qosCanvasWidth = Number(newSize.width);
                this.qosCanvasHeight = Number(newSize.height);
                this.drawQosSparkline();
              })

            this.renderQosMetricRow(
              'RTT / Jitter',
              `${Math.max(0, Math.round(this.qosLatest.rttMs))} ms / ${Math.max(0, Math.round(this.qosLatest.jitterMs))} ms`
            )
            this.renderQosMetricRow('Packet Loss', `${Math.max(0, this.qosLatest.packetLossPct).toFixed(2)} %`)
            this.renderQosMetricRow(
              'Bitrate (Up / Down)',
              `${Math.round(this.qosLatest.outboundBitrateKbps)} / ${Math.round(this.qosLatest.inboundBitrateKbps)} kbps`
            )
            this.renderQosMetricRow('Available BWE', `${Math.round(this.qosLatest.availableSendBitrateKbps)} kbps`)
            this.renderQosMetricRow(
              'Transport / Samples',
              `${this.qosLatest.transportProtocol || 'UDP/ICE'} · ${this.qosHistoryCount} pts`
            )
          } else if (this.qosDrawerTab === QosDrawerTab.VIDEO) {
            this.renderQosMetricRow(
              'Send Video',
              `${this.qosLatest.videoSendWidth ?? 0}x${this.qosLatest.videoSendHeight ?? 0} @ ${Math.round(this.qosLatest.encodeFps)} fps`
            )
            this.renderQosMetricRow(
              'Recv Video',
              `${this.qosLatest.videoRecvWidth ?? 0}x${this.qosLatest.videoRecvHeight ?? 0} @ ${Math.round(this.qosLatest.decodeFps)} fps`
            )
            this.renderQosMetricRow(
              'Encoder',
              `${this.qosLatest.videoSendCodec || 'auto'}${(this.qosLatest.videoEncoderImpl ?? '').length > 0 ? ` · ${this.qosLatest.videoEncoderImpl ?? ''}` : ''} (${MeetingStrings.qosHardwareBadge(this.qosLatest.powerEfficientEncoder === true)})`
            )
            this.renderQosMetricRow(
              'Decoder',
              `${this.qosLatest.videoRecvCodec || 'auto'}${(this.qosLatest.videoDecoderImpl ?? '').length > 0 ? ` · ${this.qosLatest.videoDecoderImpl ?? ''}` : ''} (${MeetingStrings.qosHardwareBadge(this.qosLatest.powerEfficientDecoder === true)})`
            )
            this.renderQosMetricRow(
              'Freezes / Dropped',
              `${this.qosLatest.videoFreezeCount ?? 0} / ${this.qosLatest.videoFramesDropped ?? 0}`
            )
            this.renderQosMetricRow('Quality Limit', this.qosLatest.qualityLimitationReason || 'none')
          } else if (this.qosDrawerTab === QosDrawerTab.AUDIO) {
            this.renderQosMetricRow('Audio Codec', this.qosLatest.audioCodec || 'opus/48000')
            this.renderQosMetricRow('Audio Route', this.activeAudioRoute)
            this.renderQosMetricRow(
              'Jitter Buffer',
              `${(this.qosLatest.audioJitterBufferDelayMs ?? 0).toFixed(1)} ms`
            )
            this.renderQosMetricRow(
              'Concealed / Total',
              `${this.qosLatest.audioConcealedSamples ?? 0} / ${this.qosLatest.audioTotalSamples ?? 0}`
            )
            this.renderQosMetricRow(
              'Rx / Tx Packets',
              `${this.qosLatest.inboundPacketsReceived ?? 0} / ${this.qosLatest.outboundPacketsSent ?? 0}`
            )
          } else {
            this.renderQosMetricRow(
              'Peer Connections',
              `${this.qosLatest.successfulPeerConnectionCount ?? 0} / ${this.qosLatest.peerConnectionCount ?? 0}`
            )
            this.renderQosMetricRow('Crash / Fault Records', `${this.diagnosticsCrashCount}`)
            this.renderQosMetricRow('Meeting ID', this.meetingState.meetingId || '—')
            CohavoraPrimaryButton({
              label: MeetingStrings.qosExportDiagnosticsBtn(),
              onAction: () => {
                this.exportQosDiagnostics();
              }
            })
          }
        }
        .width('100%')
        .padding({ bottom: 16 })
      }
      .layoutWeight(1)
      .scrollBar(BarState.Off)
    }
    .width('100%')
    .height('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  private openSheet(kind: MeetingActiveSheet): void {
    this.resolvePendingSheetDismiss();
    if (this.activeSheet === MeetingActiveSheet.MINUTES && kind !== MeetingActiveSheet.MINUTES) {
      this.handleMinutesSheetClosed();
    }
    if (kind === MeetingActiveSheet.MINUTES) {
      this.minutesSheetTab = 'copilot';
      this.minutesSheetVoiceCanceled = false;
      this.confirmRoomAgent = false;
    }
    this.activeSheet = kind;
    this.sheetVisible = true;
  }

  private dismissSheet(): void {
    if (this.activeSheet === MeetingActiveSheet.MINUTES) {
      this.handleMinutesSheetClosed();
    }
    this.sheetVisible = false;
    this.stopShareTicker();
  }

  private dismissSheetAndWait(maxWaitMs: number = 350): Promise<void> {
    if (!this.sheetVisible) {
      return Promise.resolve();
    }
    this.resolvePendingSheetDismiss();
    return new Promise<void>((resolve) => {
      this.pendingSheetDismissResolve = resolve;
      this.pendingSheetDismissTimerId = setTimeout(() => {
        this.resolvePendingSheetDismiss();
      }, maxWaitMs);
      this.dismissSheet();
    });
  }

  private activeSheetHeight(): SheetSize {
    if (this.activeSheet === MeetingActiveSheet.LEAVE_CONFIRM) {
      return SheetSize.FIT_CONTENT;
    }
    if (
      this.activeSheet === MeetingActiveSheet.AUDIO_ROUTE ||
      this.activeSheet === MeetingActiveSheet.E2EE_RECOVER
    ) {
      return SheetSize.MEDIUM;
    }
    return SheetSize.LARGE;
  }

  @Builder
  private renderActiveMeetingSheet() {
    if (this.activeSheet === MeetingActiveSheet.LEAVE_CONFIRM) {
      this.renderLeaveConfirmSheet()
    } else if (this.activeSheet === MeetingActiveSheet.CHAT) {
      this.renderChatSheet()
    } else if (this.activeSheet === MeetingActiveSheet.MORE) {
      this.renderMoreSheet()
    } else if (this.activeSheet === MeetingActiveSheet.PARTICIPANTS) {
      this.renderParticipantsSheet()
    } else if (this.activeSheet === MeetingActiveSheet.AUDIO_ROUTE) {
      this.renderAudioRouteSheet()
    } else if (this.activeSheet === MeetingActiveSheet.E2EE_RECOVER) {
      this.renderE2eeRecoverSheet()
    } else if (this.activeSheet === MeetingActiveSheet.MINUTES) {
      this.renderMinutesSheet()
    } else if (this.activeSheet === MeetingActiveSheet.QOS_DRAWER) {
      this.renderQosDrawerSheet()
    } else if (this.activeSheet === MeetingActiveSheet.SHARE_PROTECTION) {
      ScreenShareProtectionSheet({
        options: this.shareOptions,
        onOptionsChange: (next: ShareProtectionOptions) => {
          this.handleShareOptionsLiveUpdate(next);
        },
        onStartShare: (next: ShareProtectionOptions) => {
          this.startLocalScreenShare(next);
        },
        onDismiss: () => {
          this.dismissSheet();
        }
      })
    } else if (this.activeSheet === MeetingActiveSheet.ACTIVE_SHARE) {
      ActiveScreenShareSheet({
        options: this.shareOptions,
        isPaused: this.sharePaused,
        annotationActive: this.annotationOverlayActive,
        elapsedMs: this.shareElapsedMs,
        capturedContentVisible: this.meetingState.screenShareCapturedContentVisible,
        onTogglePause: () => {
          this.togglePauseShare();
        },
        onToggleAnnotation: () => {
          this.closeActiveShareSheet();
          if (this.meetingState.screenShareEnabled) {
            this.onOpenSubWindowAnnotation();
          } else {
            this.annotationOverlayActive = !this.annotationOverlayActive;
          }
        },
        onOptionsChange: (next: ShareProtectionOptions) => {
          this.handleShareOptionsLiveUpdate(next);
        },
        onOpenConsole: () => {
          this.closeActiveShareSheet();
          this.onOpenShareConsole();
        },
        onSwitchShareSource: () => {
          if (this.onSwitchShareSource !== undefined) {
            this.onSwitchShareSource();
          } else if (this.meetingEngine !== null) {
            const switched: boolean = this.meetingEngine.presentSharePicker();
            if (!switched) {
              this.showTempToast(MeetingStrings.shareSwitchSourceUnsupportedToast());
            }
          }
        },
        onStopShare: () => {
          this.stopLocalScreenShare();
        }
      })
    }
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      if (this.pipComponentController !== null) {
        XComponent({
          type: XComponentType.SURFACE,
          controller: this.pipComponentController
        })
          .width(1)
          .height(1)
          .opacity(0.01)
          .enableSecure(this.meetingState.e2eeEnabled)
          .hitTestBehavior(HitTestMode.None)
      }

      Column({ space: 10 }) {
        // Immersive Meeting Top Bar
        Row({ space: 8 }) {
          Column({ space: 3 }) {
            Row({ space: 6 }) {
              Text(
                this.meetingState.title.length > 0
                  ? this.meetingState.title
                  : MeetingStrings.noMeetingTitle()
              )
                .id(CohavoraTestTags.MEETING_TITLE)
                .fontSize(15)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .maxLines(1)
                .constraintSize({ maxWidth: 160 })

              if (this.meetingState.e2eeEnabled) {
                StatusBadgePill({
                  text: MeetingStrings.e2eeActive(),
                  tone: StatusBadgeTone.SUCCESS
                })
              }

              if (
                this.meetingState.recordingStatus.phase === RecordingPhase.RECORDING ||
                this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
              ) {
                Row({ space: 4 }) {
                  Circle()
                    .width(6)
                    .height(6)
                    .fill(
                      this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
                        ? '#FFF59E0B'
                        : '#FFEF4444'
                    )
                  Text(
                    MeetingStrings.recBadgeText(
                      this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED,
                      AppLocale.formatDurationMs(this.meetingState.recordingStatus.durationMs)
                    )
                  )
                    .fontSize(10)
                    .fontWeight(FontWeight.Bold)
                    .fontColor('#FFFFFFFF')
                }
                .padding({ left: 6, right: 6, top: 2, bottom: 2 })
                .borderRadius(999)
                .backgroundColor('#33EF4444')
                .onClick(() => {
                  this.meetingEngine?.toggleLocalRecordingPause();
                })
              }
            }
            .onClick(() => {
              const idCopy: string = this.meetingState.meetingNumber.length > 0
                ? this.meetingState.meetingNumber
                : this.meetingState.meetingId;
              if (idCopy.length > 0) {
                OhosFileExporter.copyTextToClipboard(idCopy).catch(() => {});
                this.showTempToast(MeetingStrings.copiedMeetingIdToast(idCopy));
              }
            })

            Text(
              this.meetingState.reconnecting
                ? MeetingStrings.reconnecting(this.meetingState.reconnectAttempt)
                : `${this.meetingState.meetingNumber} · ${this.meetingElapsedText} · ${MeetingStrings.participantsCount(this.meetingState.participants.length)}`
            )
              .id(CohavoraTestTags.MEETING_SUBTITLE)
              .width('100%')
              .fontSize(11)
              .fontColor('#FF94A3B8')
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            if (this.qosText.length > 0 || this.meetingState.connected) {
              Text(this.qosText.length > 0 ? this.qosText : 'QoS')
                .id('cohavora_meeting_qos_pill')
                .fontSize(10.5)
                .fontColor('#FF2DD4BF')
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .constraintSize({ maxWidth: '100%' })
                .padding({ left: 6, right: 6, top: 2, bottom: 2 })
                .borderRadius(999)
                .backgroundColor('#1F2DD4BF')
                .onClick(() => {
                  if (this.meetingEngine !== null) {
                    this.qosLatest = this.meetingEngine.getLatestQos();
                    this.qosHistoryCount = this.meetingEngine.getQosHistory().length;
                    this.diagnosticsCrashCount = this.meetingEngine.getRecentCrashRecords().length;
                  }
                  this.openSheet(MeetingActiveSheet.QOS_DRAWER);
                })
            }
          }
          .alignItems(HorizontalAlign.Start)
          .layoutWeight(1)
          .clip(true)

          if (!this.hasActiveShareStage()) {
            Button(MeetingStrings.layoutLabel(this.effectiveVideoLayout()))
              .height(28)
              .fontSize(11)
              .fontColor('#FFFFFFFF')
              .backgroundColor('#22FFFFFF')
              .borderRadius(999)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                this.cycleVideoLayout();
              })
          }

          Button(MeetingStrings.landscapeBtn(this.landscapeLocked))
            .height(28)
            .fontSize(11)
            .fontColor(this.landscapeLocked ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.landscapeLocked ? '#FF2DD4BF' : '#22FFFFFF')
            .borderRadius(999)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.autoRotatedByGravity = false;
              this.setLandscapeLocked(!this.landscapeLocked);
            })

          Button(MeetingStrings.manualPipBtn())
            .height(28)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#22FFFFFF')
            .borderRadius(999)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onRequestManualPip();
            })

          if (this.hasActiveShareStage()) {
            Button(
              this.meetingState.screenShareEnabled
                ? (this.isShareContentHidden()
                    ? MeetingStrings.shareContentHiddenPill()
                    : MeetingStrings.sharing())
                : MeetingStrings.share()
            )
              .id(CohavoraTestTags.MEETING_SHARE_STATUS_PILL)
              .height(28)
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FF0B111A')
              .backgroundColor(
                this.sharePaused || this.isShareContentHidden() ? '#FFF59E0B' : '#FF2DD4BF'
              )
              .borderRadius(999)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                if (this.meetingState.screenShareEnabled) {
                  this.openActiveShareSheet();
                } else {
                  this.onOpenShareConsole();
                }
              })
          }

          Button(MeetingStrings.leave())
            .id(CohavoraTestTags.MEETING_LEAVE_BTN)
            .height(30)
            .fontSize(12)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#FFEF4444')
            .borderRadius(999)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.openSheet(MeetingActiveSheet.LEAVE_CONFIRM);
            })
        }
        .id(CohavoraTestTags.MEETING_TOP_BAR)
        .width('100%')
        .padding({
          left: 14,
          right: 14,
          top: Math.max(10, this.topAvoidInsetVp + 8),
          bottom: 4
        })

        // Multi-page Stage Pager
        Stack({ alignContent: Alignment.TopEnd }) {
          Swiper() {
            if (this.hasActiveShareStage()) {
              this.renderShareOrSpotlightPage()
              this.renderVideoGridPage()
            } else {
              this.renderVideoGridPage()
              this.renderShareOrSpotlightPage()
            }
          }
          .id(CohavoraTestTags.MEETING_STAGE_PAGER)
          .index(this.currentPagerIndex)
          .loop(false)
          .indicator(true)
          .onChange((idx: number) => {
            this.currentPagerIndex = idx;
          })
          .width('100%')
          .height('100%')

          if (this.hasActiveShareStage() && !this.voiceOnlyMode && this.pipSpeaker !== null) {
            DraggableSpeakerPip({
              roomHandle: this.roomHandle,
              participantIdentity: this.pipSpeaker.identity,
              displayName: this.pipSpeaker.displayName,
              faceUrl: this.pipSpeaker.faceUrl,
              trackSid: this.pipSpeaker.cameraTrackSid,
              cameraEnabled: this.pipSpeaker.cameraEnabled,
              micMuted: this.pipSpeaker.micMuted,
              isLocal: this.pipSpeaker.isLocal,
              mirrorHorizontal: this.userSettings.mirrorLocalCamera,
              isSecure: this.meetingState.e2eeEnabled,
              collapsed: this.pipCollapsed,
              onToggleCollapsed: () => {
                this.pipCollapsed = !this.pipCollapsed;
              },
              onFocusSpeaker: (_id: string) => {
                this.currentPagerIndex = 1;
              }
            })
            .width('100%')
            .height('100%')
            .hitTestBehavior(HitTestMode.Transparent)
          } else if (
            !this.hasActiveShareStage() &&
            !this.voiceOnlyMode &&
            this.effectiveVideoLayout() === MeetingVideoLayout.IMMERSIVE_PIP &&
            this.isGridPageActive() &&
            this.resolveImmersiveOverlayPip() !== null
          ) {
            DraggableSpeakerPip({
              roomHandle: this.roomHandle,
              participantIdentity: this.resolveImmersiveOverlayPip()!.identity,
              displayName: this.resolveImmersiveOverlayPip()!.displayName,
              faceUrl: this.resolveImmersiveOverlayPip()!.faceUrl,
              trackSid: this.resolveImmersiveOverlayPip()!.cameraTrackSid,
              cameraEnabled: this.resolveImmersiveOverlayPip()!.cameraEnabled,
              micMuted: this.resolveImmersiveOverlayPip()!.micMuted,
              isLocal: this.resolveImmersiveOverlayPip()!.isLocal,
              mirrorHorizontal: this.userSettings.mirrorLocalCamera,
              isSecure: this.meetingState.e2eeEnabled,
              collapsed: this.pipCollapsed,
              onToggleCollapsed: () => {
                this.pipCollapsed = !this.pipCollapsed;
              },
              onFocusSpeaker: (_id: string) => {
                const nowMs: number = Date.now();
                if (nowMs - this.lastPipTapAtMs < 380) {
                  this.pipSwappedLocalFirst = !this.pipSwappedLocalFirst;
                  this.lastPipTapAtMs = 0;
                  this.pushViewportPlan();
                } else {
                  this.lastPipTapAtMs = nowMs;
                }
              }
            })
            .width('100%')
            .height('100%')
            .hitTestBehavior(HitTestMode.Transparent)
          }

          if (this.meetingState.captionSettings.enabled && this.meetingState.transcripts.length > 0) {
            Column({ space: 6 }) {
              Repeat<TranscriptSegment>(this.recentOverlayCaptions())
                .each((ri: RepeatItem<TranscriptSegment>) => {
                  Column({ space: 2 }) {
                    Text(this.resolveOverlayPrimaryLine(ri.item))
                      .fontSize(13)
                      .fontWeight(FontWeight.Medium)
                      .fontColor('#FFFFFFFF')
                      .maxLines(2)
                      .textOverflow({ overflow: TextOverflow.Ellipsis })
                      .width('100%')

                    if (this.resolveOverlaySecondaryLine(ri.item).length > 0) {
                      Text(this.resolveOverlaySecondaryLine(ri.item))
                        .fontSize(12)
                        .fontColor('#FF9FE8DF')
                        .maxLines(2)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                        .width('100%')
                    }
                  }
                  .width('100%')
                })
                .key((seg: TranscriptSegment) =>
                  `${seg.segmentId}_${seg.isFinal ? 1 : 0}_${seg.text.length}_${(seg.translatedText ?? '').length}_${this.activeCaptionDisplayMode}`
                )
            }
            .width('92%')
            .padding({ left: 12, right: 12, top: 8, bottom: 8 })
            .borderRadius(12)
            .backgroundColor('#CC0B111A')
            .position({ x: '4%', y: '74%' })
            .hitTestBehavior(HitTestMode.None)
          }

          if (this.toastBannerText.length > 0) {
            Text(this.toastBannerText)
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor('#FFFFFFFF')
              .maxLines(3)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .constraintSize({ maxWidth: '88%' })
              .padding({ left: 14, right: 14, top: 8, bottom: 8 })
              .borderRadius(16)
              .backgroundColor('#CC0B111A')
              .margin({ top: 14, left: 14, right: 14 })
              .hitTestBehavior(HitTestMode.None)
          }

          if (this.meetingState.screenShareEnabled && this.shareOptions.floatingBar) {
            ShareFloatingOverlayBar({
              isPaused: this.sharePaused,
              audioEnabled: this.shareOptions.captureSystemAudio,
              elapsedMs: this.shareElapsedMs,
              onToggleAudio: () => {
                this.handleShareOptionsLiveUpdate({
                  captureSystemAudio: !this.shareOptions.captureSystemAudio,
                  privacyMode: this.shareOptions.privacyMode,
                  callProtection: this.shareOptions.callProtection,
                  floatingBar: this.shareOptions.floatingBar,
                  highClarity: this.shareOptions.highClarity,
                  skipPromptNextTime: this.shareOptions.skipPromptNextTime
                });
              },
              onTogglePause: () => {
                this.togglePauseShare();
              },
              onStopShare: () => {
                this.stopLocalScreenShare();
              }
            })
            .width('100%')
            .height('100%')
          }
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ left: 10, right: 10 })

        // Floating Dark Glass Bottom Dock
        Row({ space: 6 }) {
          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_MIC_BTN,
            label: MeetingStrings.mic(),
            active: this.meetingState.micEnabled,
            danger: !this.meetingState.micEnabled,
            badgeCount: 0,
            onTap: () => {
              this.handleMicToggle();
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_SPEAKER_BTN,
            label: MeetingStrings.speaker(),
            active: this.meetingState.speakerEnabled,
            danger: false,
            badgeCount: 0,
            onTap: () => {
              if (this.meetingEngine !== null) {
                this.meetingEngine.toggleSpeaker();
              }
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_CAM_BTN,
            label: MeetingStrings.camera(),
            active: this.meetingState.cameraEnabled,
            danger: false,
            badgeCount: 0,
            onTap: () => {
              this.handleCameraToggle();
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_SHARE_BTN,
            label: this.meetingState.screenShareEnabled ? MeetingStrings.sharing() : MeetingStrings.share(),
            active: this.meetingState.screenShareEnabled,
            danger: false,
            badgeCount: 0,
            onTap: () => {
              this.handleShareButtonClick();
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_WHITEBOARD_BTN,
            label: MeetingStrings.whiteboard(),
            active: this.showInlineWhiteboard,
            danger: false,
            badgeCount: 0,
            onTap: () => {
              this.showInlineWhiteboard = true;
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_CHAT_BTN,
            label: MeetingStrings.chat(),
            active: this.sheetVisible && this.activeSheet === MeetingActiveSheet.CHAT,
            danger: false,
            badgeCount: this.unreadChatCount,
            onTap: () => {
              this.unreadChatCount = 0;
              this.openSheet(MeetingActiveSheet.CHAT);
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_MORE_BTN,
            label: MeetingStrings.more(),
            active: this.sheetVisible && this.activeSheet === MeetingActiveSheet.MORE,
            danger: false,
            badgeCount: 0,
            onTap: () => {
              this.openSheet(MeetingActiveSheet.MORE);
            }
          })
          .layoutWeight(1)
        }
        .id(CohavoraTestTags.MEETING_DOCK)
        .width('100%')
        .constraintSize({ maxWidth: 540 })
        .padding({ left: 10, right: 10, top: 8, bottom: 8 })
        .margin({
          left: 12,
          right: 12,
          bottom: Math.max(12, this.bottomAvoidInsetVp + 8)
        })
        .borderRadius(22)
        .backgroundColor('#EE121A26')
        .border({ width: 1, color: '#2EFFFFFF' })
      }
      .width('100%')
      .height('100%')
      .backgroundColor('#FF090E16')

      if (this.showInlineWhiteboard) {
        WhiteboardScreen({
          roomHandle: this.roomHandle,
          localIdentity: this.meetingState.localIdentity,
          isHost: this.isLocalHost(),
          meetingEngine: this.meetingEngine,
          onClose: () => {
            this.showInlineWhiteboard = false;
          }
        })
        .width('100%')
        .height('100%')
      }

      if (this.proximityBlackout) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor('#FF000000')
          .hitTestBehavior(HitTestMode.Block)
      }
    }
    .id(CohavoraTestTags.MEETING_SCREEN)
    .width('100%')
    .height('100%')
    .bindSheet($$this.sheetVisible, this.renderActiveMeetingSheet(), {
      height: this.activeSheetHeight(),
      dragBar: true,
      showClose: false,
      preferType: SheetType.BOTTOM,
      backgroundColor: paletteForMode(this.themeMode).surface,
      onDisappear: () => {
        if (this.activeSheet === MeetingActiveSheet.MINUTES) {
          this.handleMinutesSheetClosed();
        }
        this.sheetVisible = false;
        this.activeSheet = MeetingActiveSheet.NONE;
        this.stopShareTicker();
        this.resolvePendingSheetDismiss();
      }
    })
  }
}
