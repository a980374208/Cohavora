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
  PipelineLatencySample,
  QosMetricsSnapshot,
  QosTier,
  RemoteControlPhase,
  RemoteControlRole,
  RecordingPhase,
  TranscriptSegment,
  UserSettings,
  VideoQualityPreset,
  ViewportTransformState,
  ShareViewportMath,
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
  CohavoraLogger,
  KernelNativeBridge,
  KernelTrackSource,
  NativeE2eeStatus,
  NativeXComponentMetrics
} from 'core_kernel';
import {
  AvatarCircleV2,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraOutlineButton,
  CohavoraPrimaryButton,
  EffectBackground,
  EffectScene,
  EffectState,
  CohavoraTestTags,
  CopilotChatPanel,
  StatusBadgePill,
  CohavoraComboBox,
  CohavoraComboOptionItem,
  StatusBadgeTone,
  ZoomableShareViewportContainer,
  paletteForMode
} from 'core_designsystem';
import {
  AiEndpointResolver,
  AiMeetingMinutes,
  AiMinutesLlmOptions,
  AiModelCapabilitiesResolver,
  AudioLevelListener,
  AudioRouteEndpoint,
  AudioRouteKind,
  BUILTIN_VIDEO_EFFECT_SCHEMA_ID,
  ChatAttachmentCoordinatorBridge,
  CrashEvidenceRecord,
  DanmakuActiveItem,
  DanmakuPolicySnapshot,
  DanmakuPollController,
  DanmakuPollControllerListener,
  EffectSchemaGroupUi,
  MediaEffectsController,
  MediaEffectsControllerListener,
  MediaEffectsUiState,
  MeetingRoomEngine,
  MeetingStateListener,
  ModerationCommandType,
  NativeVideoXComponent,
  OhosFileExporter,
  OhosScreenShareManager,
  PluginCatalogItemUi,
  PollActionOutcome,
  PollDetailSnapshot,
  PollRoomSnapshot,
  PollViewSnapshot,
  QosUpdateListener,
  RoomAgentTranslationConfig,
  StreamCancelHandle,
  StructuredMeetingMinutes,
  VideoEffectConfigUi,
  ViewportPlanUpdateOptions,
  VirtualBackgroundModeUi,
  VirtualBackgroundPresetKind,
  VirtualBackgroundPresetUi,
  createDefaultVideoEffectConfig,
  defaultVirtualBgPresets,
  hasAnyActiveVideoEffect,
  parseEffectSchemaGroups,
  parseVirtualBackgroundModeWire,
  videoEffectConfigToJson
} from 'core_media';
import {
  ActiveScreenShareSheet,
  ScreenShareProtectionSheet,
  ShareFloatingOverlayBar,
  ShareProtectionOptions,
  ShareStrings,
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
import {
  DanmakuRenderItem,
  DanmakuStageOverlay
} from './danmaku/DanmakuStageOverlay';
import { PollCreateDraftSpec, PollSheet } from './poll/PollSheet';
import { PollCardItem } from './mvd/PollCardDelegate';
import { PollOptionItem } from './mvd/PollOptionRowDelegate';
import {
  VideoEffectsConfigState,
  VideoEffectsSheet,
  VideoPluginCatalogItem,
  VideoSchemaControlItem,
  VideoSchemaOptionItem,
  VirtualBgPresetItem,
  createDefaultVideoEffectsConfigState
} from './effects/VideoEffectsSheet';

const LOG_TAG: string = 'MeetingScreen';

const ROOM_AGENT_ZH: Map<string, string> = new Map<string, string>([
  ['endpoint_label', '翻译接口地址 (Endpoint)'],
  ['model_label', '翻译模型 (Model)'],
  ['api_key_label', 'API 密钥（仅本场临时生效）'],
  ['loopback_optional', '本地回环服务可留空'],
  ['hide', '隐藏'],
  ['show', '显示'],
  ['system_prompt_label', '翻译系统提示词 (SystemPrompt)'],
  ['system_prompt_placeholder', '可选自定义提示词（支持 {target_language} 占位符）'],
  ['invalid_override_hint', '请填写有效的 HTTPS/回环接口地址、模型名称与 API 密钥（本地回环可留空）。'],
  ['recommended_badge', '优先推荐']
]);

const ROOM_AGENT_EN: Map<string, string> = new Map<string, string>([
  ['endpoint_label', 'Translation Endpoint'],
  ['model_label', 'Translation Model'],
  ['api_key_label', 'API Key (session only)'],
  ['loopback_optional', 'Optional for local loopback'],
  ['hide', 'Hide'],
  ['show', 'Show'],
  ['system_prompt_label', 'Translation System Prompt'],
  ['system_prompt_placeholder', 'Optional custom prompt ({target_language} supported)'],
  ['invalid_override_hint', 'Provide a valid HTTPS/loopback endpoint, model, and API key (optional on loopback).'],
  ['recommended_badge', 'Recommended']
]);

function roomAgentLocalized(key: string, langCode: string): string {
  const table: Map<string, string> = langCode === 'en' ? ROOM_AGENT_EN : ROOM_AGENT_ZH;
  return table.get(key) ?? key;
}

interface MoreActionTileSpec {
  key: string;
  label: string;
  symbolRes: Resource;
  accentOverride?: string;
  highlighted?: boolean;
  testTag?: string;
  onTap: () => void;
}

@Component
struct MeetingDockButton {
  @Prop tag: string = '';
  @Prop label: string = '';
  @Prop active: boolean = false;
  @Prop danger: boolean = false;
  @Prop badgeCount: number = 0;
  @Prop a11yText: string = '';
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
    .accessibilityText(this.a11yText.length > 0 ? this.a11yText : this.label)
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
  @Param tileIdentity: string = '';
  @Param tileCameraTrackSid: string = '';
  @Param tileCameraEnabled: boolean = false;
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
    const id: string = this.tile !== null ? this.tile.identity : this.tileIdentity;
    const sid: string = this.tile !== null ? this.tile.cameraTrackSid : this.tileCameraTrackSid;
    const cam: boolean = this.tile !== null ? this.tile.cameraEnabled : this.tileCameraEnabled;
    return `${this.roomHandle}|${id}|${sid}|${cam ? 1 : 0}|${this.voiceOnlyMode ? 1 : 0}|${this.surfaceActive ? 1 : 0}`;
  }

  @Monitor('tile', 'tileIdentity', 'tileCameraTrackSid', 'tileCameraEnabled', 'roomHandle', 'voiceOnlyMode', 'surfaceActive')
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
              onFirstFrameRendered: (bindingKey: string): void => {
                if (
                  this.tile !== null &&
                  this.shouldShowLiveVideo() &&
                  this.surfaceActive &&
                  bindingKey.indexOf(`|${this.roomHandle}|${this.tile.identity}|${this.tile.cameraTrackSid}|`) >= 0
                ) {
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

        if (this.tile.handRaised) {
          Row() {
            Row({ space: 4 }) {
              SymbolGlyph($r('sys.symbol.hand_raised_fingers_spread'))
                .fontSize(12)
                .fontColor(['#FF0B111A'])
                .renderingStrategy(SymbolRenderingStrategy.SINGLE)
                .accessibilityLevel('no')
              Text(MeetingStrings.handRaisedBadge())
                .fontSize(10)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FF0B111A')
            }
            .padding({ left: 7, right: 7, top: 3, bottom: 3 })
            .borderRadius(999)
            .backgroundColor('#FFF59E0B')
          }
          .width('100%')
          .justifyContent(FlexAlign.End)
          .padding({ top: 8, right: 8 })
          .position({ x: 0, y: 0 })
          .hitTestBehavior(HitTestMode.None)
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
  QOS_DRAWER = 'qos_drawer',
  SIP_DTMF = 'sip_dtmf',
  POLLS = 'polls',
  VIDEO_EFFECTS = 'video_effects'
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
  @Prop viewportPageSyncPage: number = 0;
  @Prop viewportPageSyncPageSize: number = 0;
  @Prop viewportPageSyncLayoutMode: string = '';
  @Prop @Watch('onViewportPageSyncChanged') viewportPageSyncNonce: number = 0;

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
  @Prop @Watch('tryAutoLaunchShare') shareAutoLaunchNonce: number = 0;
  onConsumeWirelessShare: (nonce: number) => void = (_nonce: number) => {};
  onStartScreenShare?: (opts: ShareProtectionOptions) => Promise<MediaIntentOutcome> | undefined;
  onOpenWhiteboardScreen: () => void = () => {};
  onOpenSubWindowAnnotation: () => void = () => {};
  onShareOptionsChanged: (next: ShareProtectionOptions) => void = (_opts: ShareProtectionOptions) => {};
  onPrivacyShieldActiveChanged: (active: boolean) => void = (_active: boolean) => {};
  onToggleShareOrientation: () => void = () => {};
  onLandscapeLockChanged: (locked: boolean) => void = (_locked: boolean) => {};
  onRequestManualPip: () => void = () => {};
  onOpenMeetingSettings: () => void = () => {};
  onRemoveParticipantRest: (targetIdentity: string) => void = (_id: string) => {};
  onTransferHostRest: (targetIdentity: string) => void = (_id: string) => {};

  @State meetingState: MeetingUiState = createInitialMeetingUiState();
  @State transcriptSegments: Array<TranscriptSegment> = [];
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
  @State private remoteControlPhase: RemoteControlPhase = RemoteControlPhase.IDLE;
  @State private remoteControlRole: RemoteControlRole = RemoteControlRole.NONE;
  @State private remoteControlNotice: string = '';
  @State videoLayout: MeetingVideoLayout = MeetingVideoLayout.SPEAKER_FOCUS;
  @State userPickedLayout: boolean = false;
  @State gridPageIndex: number = 0;
  @State gridPageCount: number = 1;
  @State pipSwappedLocalFirst: boolean = false;
  @State landscapeLocked: boolean = false;
  @State meetingElapsedText: string = '00:00';
  @State toastBannerText: string = '';
  @State handToastAction: boolean = false;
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
  @State dtmfMaskedText: string = '';
  @State dtmfShowExtended: boolean = false;
  @State dtmfSending: boolean = false;
  @State dtmfTargetIdentity: string = '';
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
  @State activeAudioRoute: AudioRouteKind = AudioRouteKind.SYSTEM_DEFAULT;
  @State pipSpeaker: ParticipantUiState | null = null;
  @State audioRoutesSnapshot: Array<AudioRouteEndpoint> = [];
  @State proximityBlackout: boolean = false;
  @State captionBarVisible: boolean = true;
  @State danmakuRenderItems: Array<DanmakuRenderItem> = [];
  @State danmakuPolicy: DanmakuPolicySnapshot = {
    enabled: true,
    hostOnly: false,
    localVisible: true,
    epoch: 0,
    revision: 0,
    localIsAuthority: false
  };
  @State danmakuCooldownMs: number = 0;
  @State pollCards: Array<PollCardItem> = [];
  @State pollLocalIsHost: boolean = false;
  @State pollLocalIsAuthority: boolean = false;
  @State pollActiveUnvotedCount: number = 0;
  @State pollActionBusy: boolean = false;
  @State pollStatusBanner: string = '';
  @State pollDetailPollId: string = '';
  @State pollDetailOptionVoters: Array<Array<string>> = [];
  @State pollDetailLoading: boolean = false;
  @State pollDetailError: string = '';
  @State pollDetailHasMore: boolean = false;
  @State pollDetailLoaded: boolean = false;
  private pollDetailOffset: number = 0;
  private pollDetailRequest: number = 0;
  @State mediaEffectsConfig: VideoEffectsConfigState = createDefaultVideoEffectsConfigState();
  @State mediaEffectsHasActiveVideo: boolean = false;
  @State mediaEffectsPresets: Array<VirtualBgPresetItem> = [];
  @State mediaEffectsPlugins: Array<VideoPluginCatalogItem> = [];
  @State mediaEffectsSchemaControls: Array<VideoSchemaControlItem> = [];
  @State mediaEffectsE2eeRequired: boolean = false;
  @State mediaEffectsE2eeBlockedId: string = '';
  @State mediaEffectsStatusMessage: string = '';
  @State moreRendererMetrics: NativeXComponentMetrics = {
    bound: false,
    activeSurfaces: 0,
    renderedFrames: 0,
    droppedFrames: 0,
    hwFrames: 0,
    cpuFrames: 0,
    width: 0,
    height: 0,
    lastPtsUs: 0
  };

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
  private qosRttCanvasCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.qosCanvasSettings);
  private qosRttCanvasWidth: number = 0;
  private qosRttCanvasHeight: number = 0;

  private stateListener: MeetingStateListener | null = null;
  private transcriptUnsubscribe: (() => void) | null = null;
  private qosListener: QosUpdateListener | null = null;
  private audioLevelListener: AudioLevelListener | null = null;
  private lastGridSignature: string = '';
  private lastRecipientSignature: string = '';
  private routeListener: ((active: AudioRouteKind, routes: Array<AudioRouteEndpoint>) => void) | null = null;
  private danmakuPollListener: DanmakuPollControllerListener | null = null;
  private mediaEffectsListener: MediaEffectsControllerListener | null = null;
  private latestMediaEffectsState: MediaEffectsUiState | null = null;
  private shareStartedAtMs: number = 0;
  private shareTimerId: number = -1;
  private meetingTimerId: number = -1;
  private toastTimerId: number = -1;
  private readonly knownParticipantNames: Map<string, string> = new Map<string, string>();
  private remoteHands: Set<string> = new Set<string>();
  private trackedHandRoom: number = 0;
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
  private lastWirelessShareNonce: number = 0;
  @State private remoteShareVisible: boolean = false;
  @State private isTabletStage: boolean = false;
  private stageWidthVp: number = 360;
  private stageHeightVp: number = 640;
  private remoteShareViewportWidth: number = 0;
  private remoteShareViewportHeight: number = 0;
  private remoteShareTransform: ViewportTransformState = { scale: 1, offsetX: 0, offsetY: 0 };
  private remoteControlPanOffset: number = 0;
  private lastHandledViewportPageSyncNonce: number = 0;
  private pendingSyncGridPage: number = -1;
  private localMinutesCancelHandle: StreamCancelHandle | null = null;
  private localMinutesCanceled: boolean = false;
  private minutesSheetVoiceCanceled: boolean = false;

  aboutToAppear(): void {
    this.activeCaptionDisplayMode = this.userSettings.captionDisplayMode;
    try {
      const disp: display.Display = display.getDefaultDisplaySync();
      const density: number = Math.max(1, disp.densityPixels);
      this.syncStageMetrics(disp.width / density, disp.height / density);
    } catch (_dispErr) {
    }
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
      this.transcriptUnsubscribe = this.meetingEngine.addTranscriptListener(
        (segments: Array<TranscriptSegment>) => {
          this.transcriptSegments = segments;
        }
      );

      const qListener: QosUpdateListener = (snap: QosMetricsSnapshot) => {
        this.applyQosSnapshot(snap);
      };
      this.qosListener = qListener;
      this.meetingEngine.addQosListener(qListener);

      const aListener: AudioLevelListener = (identity: string, level: number, isSpeaking: boolean) => {
        this.storeV2.updateParticipantAudioLevel(identity, level, isSpeaking);
      };
      this.audioLevelListener = aListener;
      this.meetingEngine.addAudioLevelListener(aListener);

      const rListener = (active: AudioRouteKind, routes: Array<AudioRouteEndpoint>) => {
        const previousLabel: string = this.audioRoutesSnapshot.find(
          (entry: AudioRouteEndpoint): boolean => entry.selected)?.label ?? '';
        this.activeAudioRoute = active;
        this.audioRoutesSnapshot = routes.slice(0);
        const selectedLabel: string = routes.find((entry: AudioRouteEndpoint): boolean => entry.selected)?.label ?? '';
        if (this.meetingState.connected && previousLabel.length > 0 && selectedLabel.length > 0 &&
          previousLabel !== selectedLabel) {
          this.showTempToast(MeetingStrings.audioOutputChanged(selectedLabel), 3000);
        }
        this.updateProximityBlackout();
      };
      this.routeListener = rListener;
      this.meetingEngine.getAudioRouteController().addListener(rListener);

      const dpCtrl: DanmakuPollController = this.meetingEngine.getDanmakuPollController();
      this.syncDanmakuItems(dpCtrl.getActiveDanmakuItems());
      this.danmakuPolicy = dpCtrl.getDanmakuPolicy();
      this.danmakuCooldownMs = dpCtrl.getCooldownRemainingMs();
      this.syncPollSnapshot(dpCtrl.getPollSnapshot());
      const dpListener: DanmakuPollControllerListener = {
        onDanmakuItemsChanged: (items: Array<DanmakuActiveItem>) => {
          this.syncDanmakuItems(items);
        },
        onDanmakuPolicyChanged: (policy: DanmakuPolicySnapshot) => {
          this.danmakuPolicy = policy;
        },
        onDanmakuCooldownChanged: (remainingMs: number) => {
          this.danmakuCooldownMs = remainingMs;
        },
        onPollStateChanged: (snapshot: PollRoomSnapshot) => {
          this.syncPollSnapshot(snapshot);
        }
      };
      this.danmakuPollListener = dpListener;
      dpCtrl.addListener(dpListener);

      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const fxCtrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
      this.syncMediaEffectsFromState(fxCtrl.getState());
      const fxListener: MediaEffectsControllerListener = {
        onStateChanged: (fxState: MediaEffectsUiState) => {
          this.syncMediaEffectsFromState(fxState);
        }
      };
      this.mediaEffectsListener = fxListener;
      fxCtrl.addListener(fxListener);
    }
    this.startMeetingElapsedTicker();
    this.startGravityMonitor();
    this.startProximityMonitor();
    if (this.reopenCopilotNonce > 0) {
      this.lastHandledReopenCopilotNonce = this.reopenCopilotNonce;
      this.minutesSheetTab = 'copilot';
      this.openSheet(MeetingActiveSheet.MINUTES);
    }
    if (this.viewportPageSyncNonce > 0) {
      this.applyViewportPageSync();
    }
  }

  onViewportPageSyncChanged(): void {
    this.applyViewportPageSync();
  }

  private applyViewportPageSync(): void {
    if (
      this.viewportPageSyncNonce <= 0 ||
      this.viewportPageSyncNonce === this.lastHandledViewportPageSyncNonce
    ) {
      return;
    }
    this.lastHandledViewportPageSyncNonce = this.viewportPageSyncNonce;
    const modeRaw: string = this.viewportPageSyncLayoutMode.trim().toLowerCase();
    if (modeRaw === 'grid') {
      this.videoLayout = MeetingVideoLayout.GRID_2X2;
      this.userPickedLayout = true;
    } else if (modeRaw === 'speaker') {
      this.videoLayout = MeetingVideoLayout.SPEAKER_FOCUS;
      this.userPickedLayout = true;
    } else if (modeRaw === 'pip') {
      this.videoLayout = MeetingVideoLayout.IMMERSIVE_PIP;
      this.userPickedLayout = true;
    } else if (this.viewportPageSyncPage > 0 && this.videoLayout !== MeetingVideoLayout.GRID_2X2) {
      this.videoLayout = MeetingVideoLayout.GRID_2X2;
      this.userPickedLayout = true;
    }
    if (this.effectiveVideoLayout() === MeetingVideoLayout.GRID_2X2) {
      this.currentPagerIndex = this.hasActiveShareStage() ? 1 : 0;
    }
    this.pendingSyncGridPage = this.viewportPageSyncPage;
    this.syncGridPages(this.meetingState.participants);
    const maxPage: number = Math.max(0, this.gridPageCount - 1);
    if (this.viewportPageSyncPage <= maxPage) {
      this.gridPageIndex = Math.max(0, this.viewportPageSyncPage);
      this.pendingSyncGridPage = -1;
    } else {
      this.gridPageIndex = maxPage;
    }
    this.pushViewportPlan();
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
    this.remoteShareVisible = false;
    this.meetingEngine?.setRemoteControlViewVisible(false);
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
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'aboutToDisappearPipCleanup', err as Object);
      }
      this.lastPipTargetKey = '';
      this.lastPipRoomHandle = 0;
    }
    if (this.meetingEngine !== null) {
      if (this.transcriptUnsubscribe !== null) {
        this.transcriptUnsubscribe();
        this.transcriptUnsubscribe = null;
      }
      if (this.stateListener !== null) {
        this.meetingEngine.removeStateListener(this.stateListener);
      }
      if (this.qosListener !== null) {
        this.meetingEngine.removeQosListener(this.qosListener);
      }
      if (this.audioLevelListener !== null) {
        this.meetingEngine.removeAudioLevelListener(this.audioLevelListener);
      }
      if (this.routeListener !== null) {
        this.meetingEngine.getAudioRouteController().removeListener(this.routeListener);
      }
      if (this.danmakuPollListener !== null) {
        this.meetingEngine.getDanmakuPollController().removeListener(this.danmakuPollListener);
      }
      if (this.mediaEffectsListener !== null) {
        this.meetingEngine.getMediaEffectsController().removeListener(this.mediaEffectsListener);
      }
    }
    this.stateListener = null;
    this.qosListener = null;
    this.audioLevelListener = null;
    this.routeListener = null;
    this.danmakuPollListener = null;
    this.mediaEffectsListener = null;
    this.latestMediaEffectsState = null;
    this.v2CompatStoreRef = null;
  }

  private syncDanmakuItems(items: Array<DanmakuActiveItem>): void {
    const next: Array<DanmakuRenderItem> = [];
    for (let i: number = 0; i < items.length; i++) {
      const it: DanmakuActiveItem = items[i];
      next.push({
        trackIndex: it.trackIndex,
        startTimeMs: it.startTimeMs,
        durationMs: it.durationMs,
        speedPxPerSec: it.speedPxPerSec,
        estimatedWidthPx: it.estimatedWidthPx,
        colorIndex: it.colorIndex,
        sizeTier: it.sizeTier,
        style: it.style,
        isLocal: it.isLocal,
        id: it.id,
        senderIdentity: it.senderIdentity,
        senderName: it.senderName,
        text: it.text
      });
    }
    this.danmakuRenderItems = next;
  }

  private syncPollSnapshot(snapshot: PollRoomSnapshot): void {
    const cards: Array<PollCardItem> = [];
    for (let i: number = 0; i < snapshot.polls.length; i++) {
      const p: PollViewSnapshot = snapshot.polls[i];
      const opts: Array<PollOptionItem> = [];
      for (let j: number = 0; j < p.options.length; j++) {
        opts.push({
          index: p.options[j].index,
          text: p.options[j].text,
          count: p.options[j].count,
          percentage: p.options[j].percentage,
          voters: p.options[j].voters.map((id: string): string => this.findParticipantName(id))
        });
      }
      cards.push({
        pollId: p.pollId,
        revision: p.revision,
        title: p.title,
        status: p.status,
        statusCode: p.statusCode,
        choiceMode: p.choiceMode,
        minChoices: p.minChoices,
        maxChoices: p.maxChoices,
        anonymous: p.anonymous,
        allowChangeVote: p.allowChangeVote,
        visibility: p.visibility,
        publishOnClose: p.publishOnClose,
        createdAtMs: p.createdAtMs,
        deadlineMs: p.deadlineMs,
        creatorDisplayName: !p.anonymous && p.creatorIdentity.length > 0
          ? this.findParticipantName(p.creatorIdentity) : '',
        totalVoters: p.totalVoters,
        totalVotes: p.totalVotes,
        countsVisible: p.countsVisible,
        hasVoted: p.hasVoted,
        myOptions: p.myOptions.slice(),
        options: opts
      });
    }
    this.pollCards = cards;
    this.pollLocalIsHost = snapshot.localIsHost;
    this.pollLocalIsAuthority = snapshot.localIsAuthority;
    this.pollActiveUnvotedCount = snapshot.activeUnvotedCount;
  }

  private resolveSchemaControlCurrentValue(
    path: string,
    defaultValue: string,
    state: MediaEffectsUiState
  ): string {
    const targetPlugin: string = state.selectedSchemaPluginId.trim();
    const isBuiltin: boolean = targetPlugin.length === 0 || targetPlugin === BUILTIN_VIDEO_EFFECT_SCHEMA_ID;
    const rawJson: string = isBuiltin
      ? videoEffectConfigToJson(state.videoConfig)
      : state.videoConfig.externalPlugin.pluginParamsJson;
    if (rawJson.trim().length === 0) {
      return defaultValue;
    }
    try {
      const parsed: Object | null = JSON.parse(rawJson) as Object | null;
      if (parsed === null || typeof parsed !== 'object' || Array.isArray(parsed)) {
        return defaultValue;
      }
      const segments: Array<string> = path.split('.');
      let cursor: Object = parsed;
      for (let i: number = 0; i < segments.length; i++) {
        if (cursor === null || typeof cursor !== 'object' || Array.isArray(cursor)) {
          return defaultValue;
        }
        const rec: Record<string, Object> = cursor as Record<string, Object>;
        const nextVal: Object | undefined = rec[segments[i]];
        if (nextVal === undefined) {
          return defaultValue;
        }
        cursor = nextVal;
      }
      if (cursor !== null && typeof cursor !== 'object') {
        return String(cursor);
      }
    } catch (_) {
    }
    return defaultValue;
  }

  private syncMediaEffectsFromState(state: MediaEffectsUiState): void {
    this.latestMediaEffectsState = state;
    const cfg: VideoEffectConfigUi = state.videoConfig;
    this.mediaEffectsHasActiveVideo = hasAnyActiveVideoEffect(cfg);
    this.mediaEffectsConfig = {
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
        lutId: cfg.beauty.lutId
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
    this.mediaEffectsPresets = presets;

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
    this.mediaEffectsPlugins = plugins;

    const schemaGroups: Array<EffectSchemaGroupUi> = parseEffectSchemaGroups(state.selectedSchemaJson);
    const controls: Array<VideoSchemaControlItem> = [];
    for (let g: number = 0; g < schemaGroups.length; g++) {
      const grp: EffectSchemaGroupUi = schemaGroups[g];
      for (let p: number = 0; p < grp.properties.length; p++) {
        const prop = grp.properties[p];
        const opts: Array<VideoSchemaOptionItem> = [];
        for (let o: number = 0; o < prop.options.length; o++) {
          opts.push({ value: prop.options[o].value, label: prop.options[o].label });
        }
        controls.push({
          key: prop.key,
          path: prop.path,
          type: prop.type,
          label: prop.label,
          currentValue: this.resolveSchemaControlCurrentValue(prop.path, prop.defaultValue, state),
          minValue: prop.minValue,
          maxValue: prop.maxValue,
          stepValue: prop.stepValue,
          options: opts
        });
      }
    }
    this.mediaEffectsSchemaControls = controls;
    this.mediaEffectsE2eeRequired = state.e2eeRequired;
    this.mediaEffectsE2eeBlockedId = state.e2eeBlockedPluginId;
    this.mediaEffectsStatusMessage = state.lastActionError ? state.lastActionMessage : '';
  }

  private toNativeVideoConfig(src: VideoEffectsConfigState): VideoEffectConfigUi {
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
      lutId: src.beauty.lutId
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

  private handleSelectVirtualBgPreset(preset: VirtualBgPresetItem): void {
    if (this.meetingEngine === null) {
      return;
    }
    const ctrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
    const currentPresets: Array<VirtualBackgroundPresetUi> =
      this.latestMediaEffectsState !== null
        ? this.latestMediaEffectsState.virtualBgPresets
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

  private handleUpdateVideoSchemaValue(path: string, rawValue: string): void {
    if (this.meetingEngine === null) {
      return;
    }
    const ctrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
    const state: MediaEffectsUiState = ctrl.getState();
    const targetPlugin: string = state.selectedSchemaPluginId.trim().length > 0
      ? state.selectedSchemaPluginId.trim()
      : BUILTIN_VIDEO_EFFECT_SCHEMA_ID;

    let ctrlType: string = 'string';
    for (let i: number = 0; i < this.mediaEffectsSchemaControls.length; i++) {
      if (this.mediaEffectsSchemaControls[i].path === path) {
        ctrlType = this.mediaEffectsSchemaControls[i].type;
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

  private applyEngineState(next: MeetingUiState): void {
    const prevShareId: string = this.meetingState.activeShareParticipantId;
    this.meetingState = next;
    this.tryAutoLaunchShare();
    let pollNamesChanged: boolean = false;
    if (prevShareId.trim().length === 0 && next.activeShareParticipantId.trim().length > 0) {
      this.currentPagerIndex = 0;
    }
    if (this.meetingEngine !== null) {
      this.roomHandle = this.meetingEngine.getRoomHandle();
      this.sharePaused = this.meetingEngine.getScreenShareManager().isPaused();
      const rc = this.meetingEngine.getRemoteControlState();
      this.remoteControlPhase = rc.phase;
      this.remoteControlRole = rc.role;
      this.remoteControlNotice = this.meetingEngine.getRemoteControlStatusNotice();
    }
    this.syncRemoteControlViewport();
    if (this.trackedHandRoom !== this.roomHandle || !next.connected) {
      this.trackedHandRoom = this.roomHandle;
      this.remoteHands.clear();
      this.knownParticipantNames.clear();
      this.lastGridSignature = '';
      this.lastRecipientSignature = '';
    }
    if (next.connected) {
      const raised: Set<string> = new Set<string>();
      const newlyRaised: Array<string> = [];
      for (const participant of next.participants) {
        if (participant.displayName.length > 0 && participant.displayName !== participant.identity &&
          (this.knownParticipantNames.has(participant.identity) || this.knownParticipantNames.size < 512)) {
          if (this.knownParticipantNames.get(participant.identity) !== participant.displayName) {
            this.knownParticipantNames.set(participant.identity, participant.displayName);
            pollNamesChanged = true;
          }
        } else if ((participant.displayName.length === 0 || participant.displayName === participant.identity) &&
          this.knownParticipantNames.delete(participant.identity)) {
          pollNamesChanged = true;
        }
        if (participant.identity === next.localIdentity || !participant.handRaised) continue;
        raised.add(participant.identity);
        if (!this.remoteHands.has(participant.identity)) newlyRaised.push(participant.displayName);
      }
      this.remoteHands = raised;
      if (newlyRaised.length > 0 && !this.shareOptions.privacyMode) {
        this.showTempToast(MeetingStrings.remoteHandRaised(newlyRaised[0], newlyRaised.length), 4500, true);
      }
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

    if (pollNamesChanged && this.pollCards.length > 0 && this.meetingEngine !== null) {
      this.syncPollSnapshot(this.meetingEngine.getDanmakuPollController().getPollSnapshot());
    }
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

  private showTempToast(msg: string, durationMs: number = 2800, opensParticipants: boolean = false): void {
    this.handToastAction = opensParticipants;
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
    if (this.sheetVisible && this.activeSheet === MeetingActiveSheet.MORE) {
      this.refreshMoreRendererMetrics();
    }
  }

  private refreshMoreRendererMetrics(): void {
    try {
      this.moreRendererMetrics = KernelNativeBridge.getAggregateXComponentRenderMetrics();
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'refreshMoreRendererMetrics', err as Object);
    }
  }

  private resolveActiveAudioRouteLabel(): string {
    for (let i: number = 0; i < this.audioRoutesSnapshot.length; i++) {
      if (this.audioRoutesSnapshot[i].selected && this.audioRoutesSnapshot[i].label.trim().length > 0) {
        return this.audioRoutesSnapshot[i].label.trim();
      }
    }
    switch (this.activeAudioRoute) {
      case AudioRouteKind.SYSTEM_DEFAULT:
        return AppStrings.get('media_route_system_default');
      case AudioRouteKind.SPEAKER:
        return AppStrings.get('media_route_speaker');
      case AudioRouteKind.EARPIECE:
        return AppStrings.get('media_route_earpiece');
      case AudioRouteKind.BLUETOOTH:
        return AppStrings.get('media_route_bluetooth');
      case AudioRouteKind.NEARLINK:
        return AppStrings.get('media_route_nearlink');
      case AudioRouteKind.WIRED_HEADSET:
        return AppStrings.get('media_route_wired');
      case AudioRouteKind.USB_AUDIO:
        return AppStrings.get('media_route_usb');
      default:
        return AppStrings.get('media_route_speaker');
    }
  }

  private handleToggleHandRaised(): void {
    if (this.meetingEngine === null) {
      return;
    }
    const nextRaised: boolean = this.meetingEngine.toggleHandRaised();
    this.showTempToast(MeetingStrings.handRaisedToast(nextRaised), 2200);
    if (this.sheetVisible && this.activeSheet === MeetingActiveSheet.MORE) {
      this.dismissSheet();
    }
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
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'gravitySensorUnavailable', CohavoraLogger.formatSafeError(err as Object));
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
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'proximitySensorUnavailable', CohavoraLogger.formatSafeError(err as Object));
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

  private syncStageMetrics(widthVp: number, heightVp: number): boolean {
    if (!Number.isFinite(widthVp) || !Number.isFinite(heightVp) || widthVp <= 0 || heightVp <= 0) {
      return false;
    }
    const cleanW: number = Math.max(160, Math.round(widthVp));
    const cleanH: number = Math.max(90, Math.round(heightVp));
    const nextTablet: boolean = Math.min(cleanW, cleanH) >= 600;
    const sizeChanged: boolean =
      Math.abs(cleanW - this.stageWidthVp) >= 4 ||
      Math.abs(cleanH - this.stageHeightVp) >= 4 ||
      nextTablet !== this.isTabletStage;
    this.stageWidthVp = cleanW;
    this.stageHeightVp = cleanH;
    this.isTabletStage = nextTablet;
    return sizeChanged;
  }

  private resolveGridPageSize(): number {
    if (this.viewportPageSyncPageSize > 0) {
      return Math.max(1, Math.min(49, this.viewportPageSyncPageSize));
    }
    return this.isTabletStage ? 9 : 4;
  }

  private syncGridPages(participants: Array<ParticipantUiState>): void {
    const pageSize: number = this.resolveGridPageSize();
    let gridSig: string = `${pageSize}:${this.pendingSyncGridPage}`;
    for (let i = 0; i < participants.length; i++) {
      const p: ParticipantUiState = participants[i];
      gridSig += `|${p.identity}:${p.displayName}:${p.faceUrl}:${p.role}:${p.cameraEnabled ? 1 : 0}:${p.micMuted ? 1 : 0}:${p.isSpeaking ? 1 : 0}:${p.screenShareEnabled ? 1 : 0}:${p.handRaised ? 1 : 0}:${p.quality}:${p.cameraTrackSid}`;
    }
    if (gridSig === this.lastGridSignature && this.gridPageCount > 0) {
      return;
    }
    this.lastGridSignature = gridSig;

    const pageCount: number = Math.max(1, Math.ceil(participants.length / pageSize));
    this.gridPageCount = pageCount;
    if (this.pendingSyncGridPage >= 0 && this.pendingSyncGridPage < pageCount) {
      this.gridPageIndex = this.pendingSyncGridPage;
      this.pendingSyncGridPage = -1;
    } else if (this.gridPageIndex >= pageCount) {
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
    let recSig: string = this.selectedChatRecipientId;
    for (let i = 0; i < participants.length; i++) {
      const p: ParticipantUiState = participants[i];
      if (!p.isLocal) {
        recSig += `|${p.identity}:${p.displayName}`;
      }
    }
    if (recSig === this.lastRecipientSignature) {
      return;
    }
    this.lastRecipientSignature = recSig;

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
    const limit: number = this.isTabletStage ? 4 : 3;
    const out: Array<ParticipantUiState> = [];
    for (let i = 0; i < this.meetingState.participants.length && out.length < limit; i++) {
      const p = this.meetingState.participants[i];
      if (primary !== null && p.identity === primary.identity) {
        continue;
      }
      out.push(p);
    }
    return out;
  }

  onPipActiveChanged(): void {
    this.syncRemoteControlViewport();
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'syncPipSurfaceBinding', err as Object);
    }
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
    if (snap.timestampMs <= 0) {
      this.qosText = '';
      return;
    }
    const rttDisplay: string = snap.rttMs >= 0 ? `${Math.round(snap.rttMs)}ms` : '—';
    const lossDisplay: string = snap.packetLossPct >= 0 ? `${snap.packetLossPct.toFixed(1)}%` : '—';
    const bw: number = Math.max(snap.outboundBitrateKbps, snap.inboundBitrateKbps);
    const bitrate: string = bw >= 0 ? `${Math.round(bw)}kbps` : '—';
    this.qosText = `${rttDisplay} · ${lossDisplay} · ${bitrate}`;
  }

  private raisedHandCount(): number {
    return this.meetingState.participants.filter((p: ParticipantUiState): boolean =>
      p.identity !== this.meetingState.localIdentity && p.handRaised).length + (this.meetingState.handRaised ? 1 : 0);
  }

  private qosHudColor(): string {
    if (this.qosLatest.timestampMs <= 0) {
      return '#FF94A3B8';
    }
    switch (this.qosLatest.tier) {
      case QosTier.EXCELLENT: return '#FF4ADE80';
      case QosTier.GOOD: return '#FF38BDF8';
      case QosTier.FAIR: return '#FFFBBF24';
      case QosTier.POOR:
      case QosTier.CRITICAL: return '#FFEF4444';
      default: return '#FF94A3B8';
    }
  }

  private drawQosSparkline(): void {
    if (this.meetingEngine === null) {
      return;
    }
    const history: Array<QosMetricsSnapshot> = this.meetingEngine.getQosHistory();
    this.drawQosTrend(this.qosCanvasCtx, this.qosCanvasWidth, this.qosCanvasHeight, history, false);
    this.drawQosTrend(this.qosRttCanvasCtx, this.qosRttCanvasWidth, this.qosRttCanvasHeight, history, true);
  }

  private drawQosTrend(ctx: CanvasRenderingContext2D, width: number, height: number,
    history: Array<QosMetricsSnapshot>, rtt: boolean): void {
    if (width <= 10 || height <= 10) {
      return;
    }
    ctx.clearRect(0, 0, width, height);
    ctx.fillStyle = '#0E1520';
    ctx.fillRect(0, 0, width, height);
    ctx.fillStyle = '#E2E8F0';
    ctx.font = '11vp sans-serif';
    if (history.length < 2) {
      ctx.textAlign = 'center';
      ctx.fillText(MeetingStrings.qosWaitingForSamples(), width / 2, height / 2);
      return;
    }
    const peak: number = history.reduce((maxValue: number, sample: QosMetricsSnapshot): number =>
      Math.max(maxValue, rtt ? sample.rttMs : Math.max(sample.inboundBitrateKbps, sample.outboundBitrateKbps)), 0);
    ctx.textAlign = 'right';
    ctx.fillText(MeetingStrings.qosTrendPeak(Math.round(peak), rtt ? 'ms' : 'kbps'), width - 8, 16);
    ctx.lineWidth = 2;
    for (let series: number = 0; series < (rtt ? 1 : 2); series++) {
      ctx.strokeStyle = rtt ? '#F59E0B' : (series === 0 ? '#22C55E' : '#38BDF8');
      ctx.beginPath();
      history.forEach((sample: QosMetricsSnapshot, index: number): void => {
        const value: number = rtt ? sample.rttMs : (series === 0 ? sample.outboundBitrateKbps : sample.inboundBitrateKbps);
        const x: number = 4 + index * (width - 8) / (history.length - 1);
        const y: number = height - 6 - (height - 28) * Math.max(0, value) / Math.max(1, peak);
        if (index === 0) {
          ctx.moveTo(x, y);
        } else {
          ctx.lineTo(x, y);
        }
      });
      ctx.stroke();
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

  private quantize32Vp(vp: number): number {
    if (vp <= 0) return 0;
    return Math.max(1, Math.floor((vp + 15) / 32)) * 32;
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
    const clampedDpr: number = Math.min(4.0, Math.max(1.0, density));
    const quantizedDpr: number = Math.round(clampedDpr * 4.0) / 4.0;
    const stageW: number = Math.max(160, this.quantize32Vp(this.stageWidthVp));
    const stageH: number = Math.max(120, this.quantize32Vp(this.stageHeightVp));
    const gridPageSize: number = this.resolveGridPageSize();
    const layout: MeetingVideoLayout = this.effectiveVideoLayout();
    const remoteShareId: string = this.meetingState.activeShareParticipantId.trim();
    const remoteShareSid: string = this.meetingState.activeShareTrackSid.trim();
    const hasRemoteShare: boolean = !this.meetingState.screenShareEnabled &&
      remoteShareId.length > 0 &&
      remoteShareId !== this.meetingState.localIdentity &&
      remoteShareSid.length > 0;
    const isSharePageActive: boolean = hasRemoteShare && this.isShareStagePageActive();
    const isShareDetachedPage: boolean = hasRemoteShare && !isSharePageActive;

    const visible: Array<string> = [];
    let layoutInt: number = 0;
    let maxTiles: number = gridPageSize;
    let effectivePage: number = 0;
    if (this.voiceOnlyMode) {
      layoutInt = layout === MeetingVideoLayout.GRID_2X2 ? 0 : (layout === MeetingVideoLayout.IMMERSIVE_PIP ? 2 : 1);
      maxTiles = 0;
    } else if (isSharePageActive) {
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
      maxTiles = this.isTabletStage ? 5 : 4;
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
      maxTiles = gridPageSize;
      effectivePage = Math.max(0, this.gridPageIndex);
      const start: number = effectivePage * maxTiles;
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
    const opts: ViewportPlanUpdateOptions = {
      stageWidthVp: stageW,
      stageHeightVp: stageH,
      devicePixelRatio: quantizedDpr,
      remoteVideoEnabled: !this.voiceOnlyMode,
      windowVisible: true,
      pageSize: gridPageSize,
      localParticipantPresent: this.meetingState.cameraEnabled,
      localScreenSharePresent: this.meetingState.screenShareEnabled,
      shareParticipantIdentity: isSharePageActive ? remoteShareId : '',
      shareTrackSid: isSharePageActive ? remoteShareSid : '',
      detachedShareActive: isShareDetachedPage && !this.voiceOnlyMode,
      detachedShareWidthVp: isShareDetachedPage ? stageW : 0,
      detachedShareHeightVp: isShareDetachedPage ? stageH : 0,
      detachedShareParticipantIdentity: isShareDetachedPage ? remoteShareId : '',
      detachedShareTrackSid: isShareDetachedPage ? remoteShareSid : ''
    };
    this.meetingEngine.updateViewportPlan(
      maxTiles,
      reqW,
      reqH,
      this.meetingState.pinnedParticipantId,
      visible,
      layoutInt,
      effectivePage,
      opts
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

  private tryAutoLaunchShare(): void {
    const nonce: number = this.shareAutoLaunchNonce;
    if (nonce <= 0 || nonce === this.lastWirelessShareNonce || !this.meetingState.connected ||
      this.meetingEngine === null) return;
    this.lastWirelessShareNonce = nonce;
    this.onConsumeWirelessShare(nonce);
    if (this.meetingState.screenShareEnabled) {
      this.openActiveShareSheet();
    } else if (!this.shareStarting) {
      this.startLocalScreenShare(this.shareOptions);
    }
  }

  private syncRemoteControlViewport(): void {
    this.meetingEngine?.setRemoteControlViewVisible(this.remoteShareVisible && !this.pipActive &&
      this.meetingState.connected && !this.meetingState.screenShareEnabled && this.isShareStagePageActive() &&
      this.meetingState.activeShareParticipantId.length > 0);
  }

  private remoteControlOwnsInput(): boolean {
    return this.remoteShareVisible && this.meetingState.connected && !this.pipActive && this.isShareStagePageActive() &&
      this.remoteControlRole === RemoteControlRole.VIEWER_CONTROLLER &&
      this.remoteControlPhase === RemoteControlPhase.ACTIVE && !this.annotationOverlayActive;
  }

  private remoteControlBusy(): boolean {
    return this.remoteControlPhase === RemoteControlPhase.REQUESTING ||
      this.remoteControlPhase === RemoteControlPhase.PENDING_APPROVAL ||
      this.remoteControlPhase === RemoteControlPhase.ACTIVE;
  }

  private sendShareControl(x: number, y: number, scroll: number = 0): void {
    if (!this.remoteControlOwnsInput() || this.meetingEngine === null ||
      this.remoteShareViewportWidth <= 0 || this.remoteShareViewportHeight <= 0 ||
      this.remoteShareFrameWidth <= 0 || this.remoteShareFrameHeight <= 0) return;
    const point: Array<number> = ShareViewportMath.inverseTransformNormalized(
      x, y, this.remoteShareViewportWidth, this.remoteShareViewportHeight,
      this.remoteShareFrameWidth, this.remoteShareFrameHeight, this.remoteShareTransform);
    if (point[0] <= 0 || point[0] >= 1 || point[1] <= 0 || point[1] >= 1) return;
    if (scroll !== 0) {
      this.meetingEngine.sendRemoteControlScroll(point[0], point[1], scroll);
    } else {
      this.meetingEngine.sendRemoteControlTap(point[0], point[1], 1);
    }
  }

  private meetingTopSubtitle(): string {
    if (this.meetingState.reconnecting) {
      return MeetingStrings.reconnecting(this.meetingState.reconnectAttempt);
    }
    if (!this.meetingState.connected) return MeetingStrings.meetingConnecting();
    const code: string = this.meetingState.meetingNumber.trim();
    if (code.length === 0 || this.meetingState.title.replace(/\s/g, '').includes(code.replace(/\s/g, ''))) {
      return this.meetingElapsedText;
    }
    return code + ' \u00B7 ' + this.meetingElapsedText;
  }

  @Builder
  private meetingTopAction(glyph: string, label: string, onAction: () => void, selected: boolean = false) {
    Button(glyph)
      .width(28)
      .height(30)
      .padding(0)
      .fontSize(16)
      .fontColor(selected ? '#FF0B111A' : '#FFFFFFFF')
      .backgroundColor(selected ? '#FF2DD4BF' : '#22FFFFFF')
      .borderRadius(8)
      .accessibilityText(label)
      .onClick(() => { onAction(); })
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
      await this.dismissSheetAndWait(350);
      if (this.meetingEngine === null) {
        return;
      }
      if (!this.meetingState.screenShareEnabled) {
        if (!OhosScreenShareManager.isEmulatorDevice()) {
          this.showTempToast(AppStrings.get('share_starting_prompt'), 2500);
        }
        let outcome: MediaIntentOutcome;
        if (this.onStartScreenShare !== undefined) {
          const request: Promise<MediaIntentOutcome> | undefined = this.onStartScreenShare(this.shareOptions);
          if (request === undefined) return;
          outcome = await request;
        } else {
          this.onShareOptionsChanged(this.shareOptions);
          outcome = await this.meetingEngine.toggleScreenShare(true, toMediaShareOptions(opts));
        }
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
        const name: string = this.meetingState.participants[i].displayName.trim();
        return name.length > 0 ? name : identity;
      }
    }
    return this.knownParticipantNames.get(identity) ?? identity;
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
        this.transcriptSegments,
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'exportGeneratedMinutesMarkdown', err as Object);
    }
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

  private meetingComboOption(id: string, title: string, selected: string): CohavoraComboOptionItem {
    return { id: id, title: title, subtitle: '', selected: id === selected,
      badgeText: '', badgeTone: StatusBadgeTone.NEUTRAL };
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
    OhosFileExporter.copyTextToClipboard(lines.join('\n')).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'copyCopilotFallback', err);
    });
    this.showTempToast(MeetingStrings.copilotExportedToast());
  }

  private recentOverlayCaptions(): Array<TranscriptSegment> {
    const list: Array<TranscriptSegment> = this.transcriptSegments;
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
  private renderRemoteShareAnnotation(passive: boolean) {
    if (this.meetingEngine !== null) {
      ShareAnnotationOverlay({
        roomHandle: this.roomHandle,
        localIdentity: this.meetingState.localIdentity,
        targetStreamId: this.meetingState.activeShareTrackSid,
        drawMode: !passive && this.annotationDrawMode,
        hideBottomToolbar: passive,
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
      .hitTestBehavior(passive ? HitTestMode.None :
        (this.annotationDrawMode ? HitTestMode.Default : HitTestMode.Transparent))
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
          Button(MeetingStrings.share())
            .height(40)
            .fontSize(13)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#28FFFFFF')
            .borderRadius(14)
            .onClick(() => {
              this.openActiveShareSheet();
            })

          Button(MeetingStrings.annotateBtn())
            .height(40)
            .fontSize(13)
            .fontColor('#FF0B111A')
            .backgroundColor('#FF2DD4BF')
            .borderRadius(14)
            .onClick(() => {
              this.onOpenSubWindowAnnotation();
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
          zoomEnabled: !this.annotationOverlayActive && !this.remoteControlOwnsInput(),
          overlayPassThrough: true,
          stageTag: CohavoraTestTags.MEETING_SHARE_VIEWPORT,
          contentWidth: this.remoteShareFrameWidth,
          contentHeight: this.remoteShareFrameHeight,
          onTransformChanged: (t: ViewportTransformState) => {
            this.remoteShareTransform = t;
            if (Math.round(t.scale * 10) !== Math.round(this.shareZoomScale * 10)) {
              this.shareZoomScale = t.scale;
            }
          },
          content: () => {
            this.renderRemoteShareVideo();
          },
          overlayContent: () => {
            if (!this.annotationOverlayActive) {
              this.renderRemoteShareAnnotation(true);
            }
          }
        })
        .width('100%')
        .height('100%')

        if (this.remoteControlOwnsInput()) {
          Column()
            .width('100%')
            .height('100%')
            .backgroundColor('transparent')
            .onClick((event: ClickEvent) => { this.sendShareControl(event.x, event.y); })
            .gesture(PanGesture({ fingers: 1 })
              .onActionStart((event: GestureEvent) => { this.remoteControlPanOffset = event.offsetY; })
              .onActionUpdate((event: GestureEvent) => {
                const delta: number = Math.round((event.offsetY - this.remoteControlPanOffset) * 4);
                if (delta !== 0 && event.fingerList.length > 0) {
                  this.remoteControlPanOffset = event.offsetY;
                  const finger = event.fingerList[0];
                  this.sendShareControl(finger.localX, finger.localY, delta);
                }
              }))
        }

        if (this.annotationOverlayActive) {
          this.renderRemoteShareAnnotation(false);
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
            .fontColor('#FFFFFFFF')
            .backgroundColor('#AA111824')
            .borderRadius(999)
            .margin({ right: 6, bottom: 6 })
            .onClick(() => {
              this.annotationOverlayActive = !this.annotationOverlayActive;
            })

          Button(this.remoteControlBusy() ? ShareStrings.releaseRemoteControl() : ShareStrings.requestRemoteControl())
            .height(28)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor(this.remoteControlOwnsInput() ? '#FF0F766E' : '#AA111824')
            .borderRadius(999)
            .margin({ right: 6, bottom: 6 })
            .onClick(() => {
              if (this.remoteControlBusy()) {
                this.meetingEngine?.releaseRemoteControl();
              } else {
                this.annotationOverlayActive = false;
                this.meetingEngine?.requestRemoteControl();
              }
            })
          if (this.remoteControlNotice.length > 0) {
            StatusBadgePill({ text: this.remoteControlNotice, tone: StatusBadgeTone.NEUTRAL })
          }
        }
        .width('100%')
        .padding(10)
        .hitTestBehavior(HitTestMode.Transparent)
      }
      .onSizeChange((_oldSize: SizeOptions, size: SizeOptions) => {
        this.remoteShareViewportWidth = Number(size.width);
        this.remoteShareViewportHeight = Number(size.height);
      })
      .onVisibleAreaChange([0, 0.5], (visible: boolean, ratio: number) => {
        this.remoteShareVisible = visible && ratio >= 0.5;
        this.syncRemoteControlViewport();
      })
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
            tileIdentity: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.identity
              : '',
            tileCameraTrackSid: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.cameraTrackSid
              : '',
            tileCameraEnabled: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.cameraEnabled
              : false,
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
      tileIdentity: slot !== null ? slot.identity : '',
      tileCameraTrackSid: slot !== null ? slot.cameraTrackSid : '',
      tileCameraEnabled: slot !== null ? slot.cameraEnabled : false,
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
      if (page.slots.length > 4) {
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
            tileIdentity: this.resolveImmersivePrimaryParticipant() !== null
              ? this.resolveImmersivePrimaryParticipant()!.identity
              : '',
            tileCameraTrackSid: this.resolveImmersivePrimaryParticipant() !== null
              ? this.resolveImmersivePrimaryParticipant()!.cameraTrackSid
              : '',
            tileCameraEnabled: this.resolveImmersivePrimaryParticipant() !== null
              ? this.resolveImmersivePrimaryParticipant()!.cameraEnabled
              : false,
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
            tileIdentity: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.identity
              : '',
            tileCameraTrackSid: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.cameraTrackSid
              : '',
            tileCameraEnabled: this.resolvePrimarySpotlightParticipant() !== null
              ? this.resolvePrimarySpotlightParticipant()!.cameraEnabled
              : false,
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
                  tileIdentity: this.resolveSpeakerSecondaryStrip()[0].identity,
                  tileCameraTrackSid: this.resolveSpeakerSecondaryStrip()[0].cameraTrackSid,
                  tileCameraEnabled: this.resolveSpeakerSecondaryStrip()[0].cameraEnabled,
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
                  tileIdentity: this.resolveSpeakerSecondaryStrip()[1].identity,
                  tileCameraTrackSid: this.resolveSpeakerSecondaryStrip()[1].cameraTrackSid,
                  tileCameraEnabled: this.resolveSpeakerSecondaryStrip()[1].cameraEnabled,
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
                  tileIdentity: this.resolveSpeakerSecondaryStrip()[2].identity,
                  tileCameraTrackSid: this.resolveSpeakerSecondaryStrip()[2].cameraTrackSid,
                  tileCameraEnabled: this.resolveSpeakerSecondaryStrip()[2].cameraEnabled,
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
              if (this.resolveSpeakerSecondaryStrip().length > 3) {
                MeetingVideoTileV2({
                  themeMode: this.themeMode,
                  tile: this.storeV2.findTile(this.resolveSpeakerSecondaryStrip()[3].identity),
                  tileIdentity: this.resolveSpeakerSecondaryStrip()[3].identity,
                  tileCameraTrackSid: this.resolveSpeakerSecondaryStrip()[3].cameraTrackSid,
                  tileCameraEnabled: this.resolveSpeakerSecondaryStrip()[3].cameraEnabled,
                  roomHandle: this.roomHandle,
                  voiceOnlyMode: this.voiceOnlyMode,
                  mirrorLocalCamera: this.userSettings.mirrorLocalCamera,
                  surfaceActive: this.isGridPageActive(),
                  isPinned: this.resolveSpeakerSecondaryStrip()[3].identity === this.meetingState.pinnedParticipantId,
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
            this.pendingSyncGridPage = -1;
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
                .accessibilityText(AppStrings.get('a11y_btn_back'))
                .enabled(this.gridPageIndex > 0)
                .onClick(() => {
                  if (this.gridPageIndex > 0) {
                    this.pendingSyncGridPage = -1;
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
                .accessibilityText(AppStrings.get('a11y_btn_more'))
                .enabled(this.gridPageIndex + 1 < this.gridPageCount)
                .onClick(() => {
                  if (this.gridPageIndex + 1 < this.gridPageCount) {
                    this.pendingSyncGridPage = -1;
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

  private buildMoreActionRows(): Array<Array<MoreActionTileSpec>> {
    const recordingActive: boolean =
      this.meetingState.recordingStatus.phase === RecordingPhase.RECORDING ||
      this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED;
    const recDurationMs: number = this.meetingEngine !== null
      ? this.meetingEngine.getState().recordingStatus.durationMs
      : this.meetingState.recordingStatus.durationMs;
    const tiles: Array<MoreActionTileSpec> = [
      {
        key: 'raise_hand',
        label: MeetingStrings.raiseHandTile(this.meetingState.handRaised),
        symbolRes: $r('sys.symbol.hand_raised_fingers_spread'),
        highlighted: this.meetingState.handRaised,
        accentOverride: this.meetingState.handRaised ? '#FFF59E0B' : undefined,
        onTap: () => {
          this.handleToggleHandRaised();
        }
      },
      {
        key: 'captions_bar',
        label: MeetingStrings.moreCaptionsTile(this.captionBarVisible),
        symbolRes: $r('sys.symbol.AI_subtitles'),
        onTap: () => {
          this.captionBarVisible = !this.captionBarVisible;
          this.showTempToast(MeetingStrings.captionBarToast(this.captionBarVisible), 2200);
          this.dismissSheet();
        }
      },
      {
        key: 'participants',
        label: this.raisedHandCount() > 0 ? MeetingStrings.raisedHandCount(this.raisedHandCount()) :
          MeetingStrings.moreParticipantsTile(this.meetingState.participants.length),
        highlighted: this.raisedHandCount() > 0,
        accentOverride: this.raisedHandCount() > 0 ? '#FFF59E0B' : undefined,
        symbolRes: $r('sys.symbol.person_2_fill'),
        onTap: () => {
          this.openSheet(MeetingActiveSheet.PARTICIPANTS);
        }
      },
      {
        key: 'copilot_minutes',
        label: MeetingStrings.moreCopilotTile(),
        symbolRes: $r('sys.symbol.AI_star_3'),
        onTap: () => {
          this.openSheet(MeetingActiveSheet.MINUTES);
        }
      },
      {
        key: 'whiteboard',
        label: MeetingStrings.whiteboard(),
        symbolRes: $r('sys.symbol.paintbrush_fill'),
        onTap: () => {
          this.dismissSheet();
          this.showInlineWhiteboard = true;
        }
      },
      {
        key: 'local_recording',
        label: MeetingStrings.moreRecordingTile(recordingActive, AppLocale.formatDurationMs(recDurationMs)),
        symbolRes: $r('sys.symbol.record_circle'),
        highlighted: recordingActive,
        accentOverride: recordingActive ? '#FFEF4444' : undefined,
        onTap: () => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.toggleLocalRecording();
          }
          this.dismissSheet();
        }
      },
      {
        key: 'audio_route',
        label: MeetingStrings.moreAudioOutputTile(this.resolveActiveAudioRouteLabel()),
        symbolRes: $r('sys.symbol.speaker_wave_2_fill'),
        testTag: CohavoraTestTags.MEETING_MORE_AUDIO_ROUTE_TILE,
        onTap: () => {
          this.syncAudioRoutes();
          this.openSheet(MeetingActiveSheet.AUDIO_ROUTE);
        }
      },
      {
        key: 'telemetry',
        label: MeetingStrings.moreTelemetryTile(),
        symbolRes: $r('sys.symbol.waveform_path_ecg_square'),
        onTap: () => {
          if (this.meetingEngine !== null) {
            this.qosLatest = this.meetingEngine.getLatestQos();
            this.qosHistoryCount = this.meetingEngine.getQosHistory().length;
            this.diagnosticsCrashCount = this.meetingEngine.getRecentCrashRecords().length;
          }
          this.openSheet(MeetingActiveSheet.QOS_DRAWER);
        }
      },
      {
        key: 'share_protection',
        label: MeetingStrings.moreShareProtectionTile(this.meetingState.screenShareEnabled),
        symbolRes: $r('sys.symbol.slider_horizontal_2'),
        testTag: CohavoraTestTags.MEETING_MORE_SHARE_PROTECTION_TILE,
        onTap: () => {
          this.openSheet(
            this.meetingState.screenShareEnabled
              ? MeetingActiveSheet.ACTIVE_SHARE
              : MeetingActiveSheet.SHARE_PROTECTION
          );
        }
      },
      {
        key: 'voice_mode',
        label: MeetingStrings.moreVoiceModeTile(this.voiceOnlyMode),
        symbolRes: $r('sys.symbol.hi_waveform_2'),
        highlighted: this.voiceOnlyMode,
        testTag: CohavoraTestTags.MEETING_VOICE_MODE_TILE,
        onTap: () => {
          this.voiceOnlyMode = !this.voiceOnlyMode;
          this.pushViewportPlan();
          this.showTempToast(MeetingStrings.voiceModeToast(this.voiceOnlyMode), 2400);
          this.dismissSheet();
        }
      },
      {
        key: 'pip',
        label: MeetingStrings.morePipTile(),
        symbolRes: $r('sys.symbol.dual_view_PIP'),
        onTap: () => {
          this.dismissSheet();
          this.onRequestManualPip();
        }
      }
    ];

    if (this.meetingState.cameraEnabled) {
      tiles.push({
        key: 'switch_camera',
        label: MeetingStrings.moreSwitchCameraTile(),
        symbolRes: $r('sys.symbol.arrow_triangle_2_circlepath_camera'),
        onTap: () => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.switchCamera();
          }
          this.dismissSheet();
        }
      });
    }

    tiles.push({
      key: 'danmaku',
      label: MeetingStrings.moreDanmakuToggleTile(this.danmakuPolicy.localVisible),
      symbolRes: this.danmakuPolicy.localVisible
        ? $r('sys.symbol.eye')
        : $r('sys.symbol.eye_slash'),
      highlighted: this.danmakuPolicy.localVisible,
      testTag: 'cohavora_meeting_more_danmaku_tile',
      onTap: () => {
        this.meetingEngine?.getDanmakuPollController().setDanmakuLocalVisible(
          !this.danmakuPolicy.localVisible
        );
        this.dismissSheet();
      }
    });

    tiles.push({
      key: 'polls',
      label: MeetingStrings.morePollsTile(),
      symbolRes: $r('sys.symbol.dot_grid_2x2'),
      highlighted: this.pollActiveUnvotedCount > 0,
      testTag: 'cohavora_meeting_more_polls_tile',
      onTap: () => {
        this.pollStatusBanner = '';
        this.openSheet(MeetingActiveSheet.POLLS);
      }
    });

    tiles.push({
      key: 'video_effects',
      label: MeetingStrings.moreVideoEffectsTile(),
      symbolRes: $r('sys.symbol.AI_star_3'),
      highlighted: this.mediaEffectsHasActiveVideo,
      testTag: 'cohavora_meeting_more_video_effects_tile',
      onTap: () => {
        if (this.meetingEngine !== null) {
          this.meetingEngine.ensureMediaEffectsRuntimeBound();
          const fxCtrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
          fxCtrl.loadSchema(BUILTIN_VIDEO_EFFECT_SCHEMA_ID);
          this.syncMediaEffectsFromState(fxCtrl.getState());
        }
        this.openSheet(MeetingActiveSheet.VIDEO_EFFECTS);
      }
    });

    tiles.push({
      key: 'dtmf',
      label: MeetingStrings.moreDtmfTile(),
      symbolRes: $r('sys.symbol.dot_grid_2x2'),
      testTag: CohavoraTestTags.MEETING_MORE_DTMF_TILE,
      onTap: () => {
        this.openSheet(MeetingActiveSheet.SIP_DTMF);
      }
    });

    if (this.meetingState.e2eeEnabled) {
      tiles.push({
        key: 'e2ee_recover',
        label: MeetingStrings.moreE2eeRecoverTile(),
        symbolRes: $r('sys.symbol.lock_shield_fill'),
        testTag: CohavoraTestTags.MEETING_MORE_E2EE_RECOVER_TILE,
        onTap: () => {
          this.e2eeRecoveryStatusText = '';
          this.openSheet(MeetingActiveSheet.E2EE_RECOVER);
        }
      });
    }

    tiles.push({
      key: 'settings',
      label: MeetingStrings.moreSettingsTile(),
      symbolRes: $r('sys.symbol.gearshape_fill'),
      onTap: () => {
        this.dismissSheet();
        this.onOpenMeetingSettings();
      }
    });

    const rows: Array<Array<MoreActionTileSpec>> = [];
    for (let i: number = 0; i < tiles.length; i += 3) {
      rows.push(tiles.slice(i, i + 3));
    }
    return rows;
  }

  @Builder
  private renderMoreActionTile(tile: MoreActionTileSpec) {
    Column({ space: 6 }) {
      SymbolGlyph(tile.symbolRes)
        .fontSize(22)
        .fontColor([
          tile.accentOverride !== undefined
            ? tile.accentOverride
            : paletteForMode(this.themeMode).accent
        ])
        .renderingStrategy(SymbolRenderingStrategy.SINGLE)
        .accessibilityLevel('no')

      Text(tile.label)
        .fontSize(11.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
        .textAlign(TextAlign.Center)
        .maxLines(2)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
        .width('100%')
    }
    .id(tile.testTag !== undefined && tile.testTag.length > 0 ? tile.testTag : undefined)
    .accessibilityText(tile.label)
    .layoutWeight(1)
    .constraintSize({ minHeight: 74 })
    .padding({ left: 6, right: 6, top: 12, bottom: 12 })
    .borderRadius(14)
    .justifyContent(FlexAlign.Center)
    .alignItems(HorizontalAlign.Center)
    .backgroundColor(
      tile.highlighted === true
        ? paletteForMode(this.themeMode).accentSoft
        : paletteForMode(this.themeMode).surfaceAlt
    )
    .border({
      width: 1,
      color: tile.highlighted === true
        ? (tile.accentOverride !== undefined ? tile.accentOverride : paletteForMode(this.themeMode).accent)
        : paletteForMode(this.themeMode).border
    })
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      tile.onTap();
    })
  }

  @Builder
  private renderMoreSheet() {
    Column({ space: 12 }) {
      Text(MeetingStrings.moreSheetTitle())
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      Scroll() {
        Column({ space: 10 }) {
          Column({ space: 4 }) {
            Text(MeetingStrings.moreRendererSummary(this.moreRendererMetrics.activeSurfaces))
              .fontSize(13)
              .fontWeight(600)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            Text(
              MeetingStrings.moreRendererFrames(
                this.moreRendererMetrics.hwFrames,
                this.moreRendererMetrics.cpuFrames,
                this.moreRendererMetrics.droppedFrames
              )
            )
              .fontSize(11.5)
              .fontColor(paletteForMode(this.themeMode).textSub)
              .width('100%')

            if (
              this.meetingState.recordingStatus.phase === RecordingPhase.RECORDING ||
              this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
            ) {
              Row({ space: 8 }) {
                Text(
                  MeetingStrings.moreRecordingStatusSummary(
                    this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED,
                    AppLocale.formatDurationMs(
                      this.meetingEngine !== null
                        ? this.meetingEngine.getState().recordingStatus.durationMs
                        : this.meetingState.recordingStatus.durationMs
                    )
                  )
                )
                  .fontSize(11.5)
                  .fontWeight(600)
                  .fontColor(
                    this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
                      ? paletteForMode(this.themeMode).warning
                      : '#FFEF4444'
                  )
                  .layoutWeight(1)

                Button(
                  MeetingStrings.recordingPauseTile(
                    this.meetingState.recordingStatus.phase === RecordingPhase.PAUSED
                  )
                )
                  .height(28)
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).text)
                  .backgroundColor(paletteForMode(this.themeMode).surface)
                  .border({ width: 1, color: paletteForMode(this.themeMode).border })
                  .borderRadius(999)
                  .padding({ left: 10, right: 10 })
                  .onClick(() => {
                    if (this.meetingEngine !== null) {
                      this.meetingEngine.toggleLocalRecordingPause();
                    }
                  })
              }
              .width('100%')
              .margin({ top: 6 })
            } else if (
              this.meetingEngine !== null &&
              this.meetingEngine.getLastRecordingPath().length > 0
            ) {
              Text(MeetingStrings.moreRecordingReadySummary())
                .fontSize(11.5)
                .fontWeight(600)
                .fontColor(paletteForMode(this.themeMode).accent)
                .width('100%')
                .margin({ top: 4 })

              CohavoraPrimaryButton({
                label: MeetingStrings.exportRecordingTile(),
                btnHeight: 38,
                onAction: () => {
                  this.dismissSheet();
                  this.exportLastRecording();
                }
              })
              .margin({ top: 4 })
            }
          }
          .width('100%')
          .padding({ left: 14, right: 14, top: 12, bottom: 12 })
          .borderRadius(14)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .border({ width: 1, color: paletteForMode(this.themeMode).border })
          .alignItems(HorizontalAlign.Start)

          Repeat<Array<MoreActionTileSpec>>(this.buildMoreActionRows())
            .each((rowRi: RepeatItem<Array<MoreActionTileSpec>>) => {
              Row({ space: 8 }) {
                Repeat<MoreActionTileSpec>(rowRi.item)
                  .each((tileRi: RepeatItem<MoreActionTileSpec>) => {
                    this.renderMoreActionTile(tileRi.item)
                  })
                  .key((tile: MoreActionTileSpec) =>
                    `${tile.key}_${tile.label}_${tile.highlighted === true ? 1 : 0}`
                  )
                if (rowRi.item.length < 3) {
                  Column().layoutWeight(1)
                }
                if (rowRi.item.length < 2) {
                  Column().layoutWeight(1)
                }
              }
              .width('100%')
            })
            .key((rowItems: Array<MoreActionTileSpec>, rowIndex: number) =>
              `more_row_${rowIndex}_${rowItems.map((it: MoreActionTileSpec) => `${it.key}:${it.label}:${it.highlighted === true ? 1 : 0}`).join('_')}`
            )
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
    .padding({
      left: 16,
      right: 16,
      top: 6,
      bottom: Math.max(16, this.bottomAvoidInsetVp + 8)
    })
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

  private remoteSipParticipants(): Array<ParticipantUiState> {
    const out: Array<ParticipantUiState> = [];
    for (let i: number = 0; i < this.meetingState.participants.length; i++) {
      const p: ParticipantUiState = this.meetingState.participants[i];
      if (!p.isLocal && p.isSip === true && p.identity.trim().length > 0) {
        out.push(p);
      }
    }
    return out;
  }

  private resolvedDtmfTargetIdentity(): string {
    const sipList: Array<ParticipantUiState> = this.remoteSipParticipants();
    if (sipList.length === 0) {
      return '';
    }
    if (sipList.length === 1) {
      return sipList[0].identity;
    }
    for (let i: number = 0; i < sipList.length; i++) {
      if (sipList[i].identity === this.dtmfTargetIdentity) {
        return sipList[i].identity;
      }
    }
    return sipList[0].identity;
  }

  private resolvedDtmfTargetDisplayName(): string {
    const targetId: string = this.resolvedDtmfTargetIdentity();
    if (targetId.length === 0) {
      return '';
    }
    const sipList: Array<ParticipantUiState> = this.remoteSipParticipants();
    for (let i: number = 0; i < sipList.length; i++) {
      if (sipList[i].identity === targetId) {
        return sipList[i].displayName.trim().length > 0 ? sipList[i].displayName : sipList[i].identity;
      }
    }
    return targetId;
  }

  private canSendDtmf(): boolean {
    return (
      !this.meetingState.e2eeEnabled &&
      this.meetingState.connected &&
      !this.dtmfSending &&
      this.resolvedDtmfTargetIdentity().length > 0
    );
  }

  private sendDtmfKey(digit: string, code: number): void {
    if (this.meetingEngine === null || !this.canSendDtmf()) {
      return;
    }
    const targetIdentity: string = this.resolvedDtmfTargetIdentity();
    if (targetIdentity.length === 0) {
      this.showTempToast(MeetingStrings.dtmfNoSipParticipant());
      return;
    }
    this.dtmfSending = true;
    const ok: boolean = this.meetingEngine.publishDtmf(digit, code, [targetIdentity]);
    this.dtmfSending = false;
    if (ok) {
      this.dtmfMaskedText = `${this.dtmfMaskedText}•`;
      this.showTempToast(MeetingStrings.dtmfSentToast(), 1400);
    } else {
      this.showTempToast(MeetingStrings.dtmfFailedToast());
    }
  }

  @Builder
  private renderSipDtmfKeyBtn(digit: string, code: number) {
    Button(digit)
      .layoutWeight(1)
      .height(48)
      .fontSize(18)
      .fontWeight(FontWeight.Medium)
      .fontColor(paletteForMode(this.themeMode).text)
      .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
      .borderRadius(12)
      .enabled(this.canSendDtmf())
      .opacity(this.canSendDtmf() ? 1.0 : 0.45)
      .onClick(() => {
        this.sendDtmfKey(digit, code);
      })
  }

  @Builder
  private renderSipDtmfSheet() {
    Column({ space: 12 }) {
      Text(MeetingStrings.dtmfSheetTitle())
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      if (this.meetingState.e2eeEnabled) {
        Text(MeetingStrings.dtmfE2eeBlocked())
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).danger)
          .width('100%')
      } else if (this.remoteSipParticipants().length === 0) {
        Text(MeetingStrings.dtmfNoSipParticipant())
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).warning)
          .width('100%')
      } else if (this.remoteSipParticipants().length === 1) {
        Text(MeetingStrings.dtmfBoundTargetLabel(this.resolvedDtmfTargetDisplayName()))
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).textSub)
          .width('100%')
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      } else {
        Column({ space: 6 }) {
          Text(MeetingStrings.dtmfSelectTargetLabel())
            .fontSize(11.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .width('100%')

          if (this.remoteSipParticipants().length >= 3) {
            CohavoraComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.resolvedDtmfTargetDisplayName(),
              items: this.remoteSipParticipants().map((participant: ParticipantUiState): CohavoraComboOptionItem =>
                this.meetingComboOption(participant.identity,
                  participant.displayName.trim().length > 0 ? participant.displayName : participant.identity,
                  this.resolvedDtmfTargetIdentity())),
              onChoose: (id: string) => { this.dtmfTargetIdentity = id; }
            })
          } else {
            Scroll() {
              Row({ space: 6 }) {
                Repeat<ParticipantUiState>(this.remoteSipParticipants())
                  .each((ri: RepeatItem<ParticipantUiState>) => {
                    Button(ri.item.displayName.trim().length > 0 ? ri.item.displayName : ri.item.identity)
                      .height(30)
                      .fontSize(11.5)
                      .fontWeight(
                        this.resolvedDtmfTargetIdentity() === ri.item.identity
                          ? FontWeight.Bold
                          : FontWeight.Medium
                      )
                      .fontColor(
                        this.resolvedDtmfTargetIdentity() === ri.item.identity
                          ? paletteForMode(this.themeMode).onAccent
                          : paletteForMode(this.themeMode).text
                      )
                      .backgroundColor(
                        this.resolvedDtmfTargetIdentity() === ri.item.identity
                          ? paletteForMode(this.themeMode).accent
                          : paletteForMode(this.themeMode).surfaceAlt
                      )
                      .border({
                        width: 1,
                        color: this.resolvedDtmfTargetIdentity() === ri.item.identity
                          ? paletteForMode(this.themeMode).accent
                          : paletteForMode(this.themeMode).border
                      })
                      .borderRadius(999)
                      .padding({ left: 12, right: 12 })
                      .onClick(() => {
                        this.dtmfTargetIdentity = ri.item.identity;
                      })
                  })
                  .key((p: ParticipantUiState) =>
                    `sip_dtmf_${p.identity}_${p.displayName}_${this.resolvedDtmfTargetIdentity() === p.identity ? 1 : 0}`
                  )
              }
            }
            .scrollable(ScrollDirection.Horizontal)
            .scrollBar(BarState.Off)
            .width('100%')
          }
        }
        .width('100%')
      }

      Row({ space: 8 }) {
        Text(this.dtmfMaskedText.length > 0 ? this.dtmfMaskedText : MeetingStrings.dtmfEmptyHistory())
          .layoutWeight(1)
          .fontSize(this.dtmfMaskedText.length > 0 ? 18 : 12)
          .fontColor(
            this.dtmfMaskedText.length > 0
              ? paletteForMode(this.themeMode).text
              : paletteForMode(this.themeMode).textSub
          )
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
        if (this.dtmfMaskedText.length > 0) {
          Button(MeetingStrings.dtmfClearBtn())
            .height(30)
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).accent)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(8)
            .onClick(() => {
              this.dtmfMaskedText = '';
            })
        }
      }
      .width('100%')
      .padding({ left: 12, right: 10, top: 8, bottom: 8 })
      .borderRadius(12)
      .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

      Row({ space: 8 }) {
        this.renderSipDtmfKeyBtn('1', 1)
        this.renderSipDtmfKeyBtn('2', 2)
        this.renderSipDtmfKeyBtn('3', 3)
      }
      .width('100%')

      Row({ space: 8 }) {
        this.renderSipDtmfKeyBtn('4', 4)
        this.renderSipDtmfKeyBtn('5', 5)
        this.renderSipDtmfKeyBtn('6', 6)
      }
      .width('100%')

      Row({ space: 8 }) {
        this.renderSipDtmfKeyBtn('7', 7)
        this.renderSipDtmfKeyBtn('8', 8)
        this.renderSipDtmfKeyBtn('9', 9)
      }
      .width('100%')

      Row({ space: 8 }) {
        this.renderSipDtmfKeyBtn('*', 10)
        this.renderSipDtmfKeyBtn('0', 0)
        this.renderSipDtmfKeyBtn('#', 11)
      }
      .width('100%')

      if (this.dtmfShowExtended) {
        Row({ space: 8 }) {
          this.renderSipDtmfKeyBtn('A', 12)
          this.renderSipDtmfKeyBtn('B', 13)
          this.renderSipDtmfKeyBtn('C', 14)
          this.renderSipDtmfKeyBtn('D', 15)
        }
        .width('100%')
      }

      Row({ space: 10 }) {
        CohavoraOutlineButton({
          label: MeetingStrings.dtmfExtendedToggle(this.dtmfShowExtended),
          onAction: () => {
            this.dtmfShowExtended = !this.dtmfShowExtended;
          }
        })
        .layoutWeight(1)

        CohavoraPrimaryButton({
          label: MeetingStrings.dtmfCloseBtn(),
          onAction: () => {
            this.dismissSheet();
          }
        })
        .layoutWeight(1)
      }
      .width('100%')
    }
    .id(CohavoraTestTags.MEETING_DTMF_SHEET)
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

  private submitChatDraft(): void {
    const trimmed: string = this.chatInputText.trim();
    if (trimmed.length > 0 && this.meetingEngine !== null) {
      this.meetingEngine.sendChatMessage(trimmed, null, this.selectedChatRecipientId);
      this.chatInputText = '';
    }
  }

  @Builder
  private renderChatSheet() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Row({ space: 6 }) {
          Text(MeetingStrings.chatTitle())
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
            .maxLines(1)

          Text(MeetingStrings.chatCountBadge(this.meetingState.chatMessages.length))
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(paletteForMode(this.themeMode).accent)
            .padding({ left: 8, right: 8, top: 3, bottom: 3 })
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .borderRadius(999)
        }
        .layoutWeight(1)

        Button({ type: ButtonType.Normal }) {
          Row({ space: 4 }) {
            Text(
              MeetingStrings.chatRecipientPrefix(
                this.selectedChatRecipientId.length === 0
                  ? MeetingStrings.chatEveryoneOption()
                  : this.findParticipantName(this.selectedChatRecipientId)
              )
            )
              .fontSize(12)
              .fontColor(
                this.selectedChatRecipientId.length > 0
                  ? paletteForMode(this.themeMode).onAccent
                  : paletteForMode(this.themeMode).accent
              )
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .constraintSize({ maxWidth: 124 })

            SymbolGlyph($r('sys.symbol.chevron_down'))
              .fontSize(11)
              .fontColor([
                this.selectedChatRecipientId.length > 0
                  ? paletteForMode(this.themeMode).onAccent
                  : paletteForMode(this.themeMode).accent
              ])
              .accessibilityLevel('no')
          }
          .padding({ left: 10, right: 8, top: 5, bottom: 5 })
        }
        .accessibilityText(
          MeetingStrings.chatRecipientPrefix(
            this.selectedChatRecipientId.length === 0
              ? MeetingStrings.chatEveryoneOption()
              : this.findParticipantName(this.selectedChatRecipientId)
          )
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

        Button({ type: ButtonType.Circle }) {
          SymbolGlyph($r('sys.symbol.xmark'))
            .fontSize(14)
            .fontColor([paletteForMode(this.themeMode).textSub])
            .accessibilityLevel('no')
        }
        .accessibilityText(MeetingStrings.chatCloseBtn())
        .width(30)
        .height(30)
        .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
        .border({ width: 1, color: paletteForMode(this.themeMode).border })
        .onClick(() => {
          this.dismissSheet();
        })
      }
      .width('100%')

      Divider()
        .strokeWidth(1)
        .color(paletteForMode(this.themeMode).border)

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
        .padding(8)
        .backgroundColor(paletteForMode(this.themeMode).bg)
        .borderRadius(14)
        .border({ width: 1, color: paletteForMode(this.themeMode).border })
      }

      Column() {
        if (this.meetingState.chatMessages.length === 0) {
          Column({ space: 10 }) {
            Column() {
              SymbolGlyph($r('sys.symbol.message_fill'))
                .fontSize(24)
                .fontColor([paletteForMode(this.themeMode).accent])
                .accessibilityLevel('no')
            }
            .width(48)
            .height(48)
            .borderRadius(24)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .justifyContent(FlexAlign.Center)

            Text(MeetingStrings.chatEmpty())
              .fontSize(13)
              .fontColor(paletteForMode(this.themeMode).textMuted)
              .textAlign(TextAlign.Center)
          }
          .width('100%')
          .layoutWeight(1)
          .justifyContent(FlexAlign.Center)
          .alignItems(HorizontalAlign.Center)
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
      }
      .width('100%')
      .layoutWeight(1)
      .padding({ left: 10, right: 10, top: 8, bottom: 8 })
      .backgroundColor(paletteForMode(this.themeMode).bg)
      .borderRadius(16)
      .border({ width: 1, color: paletteForMode(this.themeMode).border })

      Divider()
        .strokeWidth(1)
        .color(paletteForMode(this.themeMode).border)

      Row({ space: 8 }) {
        Button(MeetingStrings.attachFile())
          .height(38)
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
          .height(38)
          .fontSize(14)
          .fontColor(paletteForMode(this.themeMode).text)
          .placeholderColor(paletteForMode(this.themeMode).textMuted)
          .backgroundColor(paletteForMode(this.themeMode).bg)
          .border({ width: 1, color: paletteForMode(this.themeMode).border })
          .borderRadius(12)
          .enterKeyType(EnterKeyType.Send)
          .onSubmit((_enterKey: EnterKeyType) => {
            this.submitChatDraft();
          })
          .onChange((val: string) => {
            this.chatInputText = val;
          })

        Button({ type: ButtonType.Normal }) {
          Row({ space: 4 }) {
            SymbolGlyph($r('sys.symbol.paperplane'))
              .fontSize(14)
              .fontColor([paletteForMode(this.themeMode).onAccent])
              .accessibilityLevel('no')
            Text(MeetingStrings.send())
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).onAccent)
          }
          .padding({ left: 12, right: 12 })
        }
        .accessibilityText(MeetingStrings.send())
        .height(38)
        .backgroundColor(paletteForMode(this.themeMode).accent)
        .opacity(this.chatInputText.trim().length > 0 ? 1.0 : 0.55)
        .borderRadius(12)
        .onClick(() => {
          this.submitChatDraft();
        })
      }
      .width('100%')
      .padding({ bottom: 6 })
    }
    .width('100%')
    .height('100%')
    .padding({ left: 16, right: 16, top: 14, bottom: 14 })
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  private captionDisplayChoices(): Array<CohavoraComboOptionItem> {
    const modes: Array<AiCaptionDisplayMode> = [AiCaptionDisplayMode.BILINGUAL,
      AiCaptionDisplayMode.TRANSLATED_ONLY, AiCaptionDisplayMode.ORIGINAL_ONLY];
    const titles: Array<string> = [MeetingStrings.captionModeBilingual(),
      MeetingStrings.captionModeTranslatedOnly(), MeetingStrings.captionModeOriginalOnly()];
    return modes.map((mode: AiCaptionDisplayMode, index: number): CohavoraComboOptionItem =>
      this.meetingComboOption(mode, titles[index], this.activeCaptionDisplayMode));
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
          ? AppStrings.get('room_agent_confirm_desc_conflict')
          : AppStrings.get('room_agent_confirm_desc_start')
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

          CohavoraComboBox({
            themeMode: this.themeMode,
            selectedTitle: this.roomAgentLanguageOptions().find((item: RoomAgentLanguageOption): boolean =>
              item.code === this.agentTargetLang)?.label ?? this.agentTargetLang,
            items: this.roomAgentLanguageOptions().map((item: RoomAgentLanguageOption): CohavoraComboOptionItem =>
              this.meetingComboOption(item.code, item.label, this.agentTargetLang)),
            onChoose: (id: string) => { this.agentTargetLang = id; }
          })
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
              Text(roomAgentLocalized('endpoint_label', this.appLangCode))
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

              Text(roomAgentLocalized('model_label', this.appLangCode))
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

              Text(roomAgentLocalized('api_key_label', this.appLangCode))
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              Row({ space: 6 }) {
                TextInput({
                  text: this.agentOverrideKey,
                  placeholder: this.isAgentOverrideLoopbackEndpoint()
                    ? roomAgentLocalized('loopback_optional', this.appLangCode)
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
                    ? roomAgentLocalized('hide', this.appLangCode)
                    : roomAgentLocalized('show', this.appLangCode)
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

              Text(roomAgentLocalized('system_prompt_label', this.appLangCode))
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')
              TextArea({
                text: this.agentOverrideSystemPrompt,
                placeholder: roomAgentLocalized('system_prompt_placeholder', this.appLangCode)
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
                Text(roomAgentLocalized('invalid_override_hint', this.appLangCode))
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
  private minutesEffect() {
    EffectBackground({
      scene: EffectScene.MINUTES,
      phase: this.isMinutesGenerating() ? EffectState.PROCESSING :
        (this.resolvedMinutesErrorText().length > 0 ? EffectState.FAILED :
          (this.generatedMinutes !== null ? EffectState.COMPLETED : EffectState.IDLE))
    })
  }

  @Builder
  private renderMinutesSheet() {
    Column({ space: 10 }) {
      Stack() {
        if (this.minutesSheetTab === 'minutes') {
          this.minutesEffect()
        }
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
                : '#00000000'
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
      }
      .width('100%')
      .height(LayoutPolicy.wrapContent)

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
                  text: roomAgentLocalized('recommended_badge', this.appLangCode),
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

        CohavoraComboBox({
          themeMode: this.themeMode,
          selectedTitle: this.captionDisplayChoices().find((item: CohavoraComboOptionItem): boolean =>
            item.selected)?.title ?? MeetingStrings.captionModeBilingual(),
          selectedSubtitle: MeetingStrings.captionDisplayLabel(),
          items: this.captionDisplayChoices(),
          onChoose: (id: string) => {
            this.activeCaptionDisplayMode = id as AiCaptionDisplayMode;
            this.onChangeCaptionDisplayMode?.(this.activeCaptionDisplayMode);
          }
        })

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
            maxHeight: this.transcriptSegments.length === 0
              ? '62%'
              : (this.confirmRoomAgent ? '56%' : '42%')
          })
        }

        if (this.transcriptSegments.length === 0) {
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
            segments: this.transcriptSegments,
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

  private latencyMs(value: number): string {
    return value >= 0 ? `${value.toFixed(1)} ms` : '—';
  }

  @Builder
  private renderPipelineTrack(row: PipelineLatencySample) {
    Column({ space: 2 }) {
      Text(MeetingStrings.pipelineTrackLabel(row.local, row.trackSid))
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
      this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Capture preprocessing'), this.latencyMs(row.captureMs))
      this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Encode'), this.latencyMs(row.encodeMs))
      this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Send queue (ms/packet)'), this.latencyMs(row.sendQueueMs))
      if (row.local) {
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Publisher link RTT'), this.latencyMs(row.linkRttMs))
      } else {
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Network (RTT estimate)'),
          this.latencyMs(row.networkRttEstimateMs))
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Receive: assembly / jitter buffer'),
          `${this.latencyMs(row.assemblyMs)} / ${this.latencyMs(row.jitterBufferMs)}`)
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Decode'), this.latencyMs(row.decodeMs))
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Render: decode to submit'), this.latencyMs(row.renderMs))
        this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Draw and submit'), this.latencyMs(row.renderDrawMs))
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
    .padding(10)
    .borderRadius(12)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }

  @Builder
  private renderQosKpi(label: string, value: string) {
    Column({ space: 4 }) {
      Text(label)
        .fontSize(11)
        .fontColor(paletteForMode(this.themeMode).textSub)
      Text(value)
        .fontSize(11)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .textAlign(TextAlign.Center)
    }
    .layoutWeight(1)
    .padding({ top: 8, bottom: 8, left: 3, right: 3 })
    .borderRadius(10)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }

  @Builder
  private renderQosDrawerSheet() {
    Column({ space: 12 }) {
      Row({ space: 8 }) {
        Column({ space: 3 }) {
          Text(MeetingStrings.qosDrawerTitle())
            .fontSize(18)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
          Text(MeetingStrings.qosSamplingHint())
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).textSub)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
        if (this.qosLatest.timestampMs > 0) {
          Text(MeetingStrings.qosQualityLabel(this.qosLatest.tier))
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.qosHudColor())
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(999)
            .padding({ top: 5, bottom: 5, left: 8, right: 8 })
        }
      }
      .width('100%')

      Row({ space: 6 }) {
        this.renderQosDrawerTabChip(QosDrawerTab.OVERVIEW, MeetingStrings.qosTabOverview())
        this.renderQosDrawerTabChip(QosDrawerTab.VIDEO, MeetingStrings.qosTabVideo())
        this.renderQosDrawerTabChip(QosDrawerTab.AUDIO, MeetingStrings.qosTabAudio())
        this.renderQosDrawerTabChip(QosDrawerTab.DIAGNOSTICS, MeetingStrings.qosTabDiagnostics())
      }
      .width('100%')

      Row({ space: 5 }) {
        this.renderQosKpi('RTT', this.qosLatest.timestampMs > 0 ? this.latencyMs(this.qosLatest.rttMs) : '—')
        this.renderQosKpi(MeetingStrings.qosMetricLabel('Jitter'),
          this.qosLatest.timestampMs > 0 ? this.latencyMs(this.qosLatest.jitterMs) : '—')
        this.renderQosKpi(MeetingStrings.qosMetricLabel('Packet Loss'),
          this.qosLatest.timestampMs > 0 && this.qosLatest.packetLossPct >= 0
            ? `${this.qosLatest.packetLossPct.toFixed(1)}%` : '—')
        this.renderQosKpi(MeetingStrings.qosMetricLabel('Up / Down'),
          this.qosLatest.timestampMs > 0 && this.qosLatest.outboundBitrateKbps >= 0 &&
            this.qosLatest.inboundBitrateKbps >= 0
            ? `${Math.round(this.qosLatest.outboundBitrateKbps)} / ${Math.round(this.qosLatest.inboundBitrateKbps)} kbps` : '—')
      }
      .width('100%')

      Scroll() {
        Column({ space: 10 }) {
          if (this.qosDrawerTab === QosDrawerTab.OVERVIEW) {
            Column({ space: 6 }) {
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

              Text(this.qosLatest.timestampMs > 0 && this.qosLatest.outboundBitrateKbps >= 0 &&
                this.qosLatest.inboundBitrateKbps >= 0
                ? MeetingStrings.qosBitrateLegend(
                  Math.round(this.qosLatest.outboundBitrateKbps), Math.round(this.qosLatest.inboundBitrateKbps)) : '—')
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)

            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            Column({ space: 6 }) {
              Text(MeetingStrings.qosRttTrendHeader())
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).textSub)
              Canvas(this.qosRttCanvasCtx)
                .width('100%')
                .height(110)
                .borderRadius(12)
                .onReady(() => { this.drawQosSparkline(); })
                .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
                  this.qosRttCanvasWidth = Number(newSize.width);
                  this.qosRttCanvasHeight = Number(newSize.height);
                  this.drawQosSparkline();
                })

            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            Column({ space: 6 }) {
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Available BWE'),
                `${Math.round(this.qosLatest.availableSendBitrateKbps)} kbps`)
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Transport / Samples'),
                `${this.qosLatest.transportProtocol || '—'} · ${MeetingStrings.qosSamples(this.qosHistoryCount)}`)
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Peer Connections'),
                `${this.qosLatest.successfulPeerConnectionCount ?? 0} / ${this.qosLatest.peerConnectionCount ?? 0}`)
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else if (this.qosDrawerTab === QosDrawerTab.VIDEO) {
            Text(MeetingStrings.qosMetricLabel('Video pipeline latency'))
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).text)
            if ((this.qosLatest.pipelineLatency?.length ?? 0) === 0) {
              Text(MeetingStrings.qosMetricLabel('Waiting for video samples'))
                .fontColor(paletteForMode(this.themeMode).textSub)
            } else {
              Repeat<PipelineLatencySample>(this.qosLatest.pipelineLatency ?? [])
                .each((item: RepeatItem<PipelineLatencySample>) => {
                  this.renderPipelineTrack(item.item)
                })
                .key((row: PipelineLatencySample): string => row.trackSid)
            }

            Column({ space: 6 }) {
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Send Video'),
                `${this.qosLatest.videoSendWidth ?? 0}x${this.qosLatest.videoSendHeight ?? 0} @ ${Math.round(this.qosLatest.encodeFps)} fps`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Recv Video'),
                `${this.qosLatest.videoRecvWidth ?? 0}x${this.qosLatest.videoRecvHeight ?? 0} @ ${Math.round(this.qosLatest.decodeFps)} fps`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Encoder'),
                `${this.qosLatest.videoSendCodec || 'auto'}${(this.qosLatest.videoEncoderImpl ?? '').length > 0 ? ` · ${this.qosLatest.videoEncoderImpl ?? ''}` : ''} (${MeetingStrings.qosHardwareBadge(this.qosLatest.powerEfficientEncoder === true)})`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Decoder'),
                `${this.qosLatest.videoRecvCodec || 'auto'}${(this.qosLatest.videoDecoderImpl ?? '').length > 0 ? ` · ${this.qosLatest.videoDecoderImpl ?? ''}` : ''} (${MeetingStrings.qosHardwareBadge(this.qosLatest.powerEfficientDecoder === true)})`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Freezes / Dropped'),
                `${this.qosLatest.videoFreezeCount ?? 0} / ${this.qosLatest.videoFramesDropped ?? 0}`
              )
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Quality Limit'), this.qosLatest.qualityLimitationReason || 'none')
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else if (this.qosDrawerTab === QosDrawerTab.AUDIO) {
            Column({ space: 6 }) {
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Room audio playout'),
                this.latencyMs(this.qosLatest.audioPlayoutMs ?? -1))

              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Audio Codec'), this.qosLatest.audioCodec || 'opus/48000')
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Audio Route'), this.activeAudioRoute)
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Jitter Buffer'),
                `${(this.qosLatest.audioJitterBufferDelayMs ?? 0).toFixed(1)} ms`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Concealed / Total'),
                `${this.qosLatest.audioConcealedSamples ?? 0} / ${this.qosLatest.audioTotalSamples ?? 0}`
              )
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Rx / Tx Packets'),
                `${this.qosLatest.inboundPacketsReceived ?? 0} / ${this.qosLatest.outboundPacketsSent ?? 0}`
              )
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else {
            Repeat<PipelineLatencySample>(this.renderDiagnosticTracks())
              .each((item: RepeatItem<PipelineLatencySample>) => {
                Column({ space: 6 }) {
                  Text(MeetingStrings.pipelineTrackLabel(false, item.item.trackSid))
                    .fontSize(12)
                    .fontColor(paletteForMode(this.themeMode).text)
                  this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Render: decode to submit'),
                    this.latencyMs(item.item.renderMs))
                  this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Draw and submit'),
                    this.latencyMs(item.item.renderDrawMs))
                }
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              })
              .key((row: PipelineLatencySample): string => row.trackSid)
            Column({ space: 6 }) {
              this.renderQosMetricRow(
                MeetingStrings.qosMetricLabel('Peer Connections'),
                `${this.qosLatest.successfulPeerConnectionCount ?? 0} / ${this.qosLatest.peerConnectionCount ?? 0}`
              )
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Crash / Fault Records'), `${this.diagnosticsCrashCount}`)
              this.renderQosMetricRow(MeetingStrings.qosMetricLabel('Meeting ID'), this.meetingState.meetingId || '—')
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            CohavoraPrimaryButton({
              label: MeetingStrings.qosExportDiagnosticsBtn(),
              onAction: () => {
                this.exportQosDiagnostics();
              }
            })
          }
        }
        .width('100%')
        .padding({ bottom: Math.max(16, this.bottomAvoidInsetVp) })
      }
      .constraintSize({ maxHeight: 480 })
      .align(Alignment.TopStart)
      .scrollBar(BarState.Off)
    }
    .width('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }

  private renderDiagnosticTracks(): Array<PipelineLatencySample> {
    return (this.qosLatest.pipelineLatency ?? []).filter((row: PipelineLatencySample): boolean => !row.local);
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
    if (kind === MeetingActiveSheet.MORE) {
      this.syncAudioRoutes();
      this.refreshMoreRendererMetrics();
    }
    this.activeSheet = kind;
    this.sheetVisible = true;
  }

  private clearPollDetail(): void {
    this.pollDetailRequest += 1;
    this.pollDetailPollId = '';
    this.pollDetailOptionVoters = [];
    this.pollDetailError = '';
    this.pollDetailHasMore = false;
    this.pollDetailLoaded = false;
    this.pollDetailOffset = 0;
    this.pollDetailLoading = false;
  }

  private requestPollDetailPage(pollId: string): void {
    const engine = this.meetingEngine;
    if (engine === null) return;
    if (this.pollDetailPollId !== pollId) {
      this.clearPollDetail();
      this.pollDetailPollId = pollId;
    }
    if (this.pollDetailLoading || (this.pollDetailLoaded && !this.pollDetailHasMore)) return;

    const offset: number = this.pollDetailOffset;
    const request: number = ++this.pollDetailRequest;
    this.pollDetailLoading = true;
    this.pollDetailError = '';
    engine.getDanmakuPollController().requestPollDetailAsync(pollId, offset)
      .then((detail: PollDetailSnapshot) => {
        if (request !== this.pollDetailRequest || engine !== this.meetingEngine) return;
        this.pollDetailLoading = false;
        if (!detail.ok) {
          if (detail.safeDetail === 'detail_unavailable') {
            this.clearPollDetail();
            this.pollDetailPollId = pollId;
          }
          this.pollDetailError = MeetingStrings.pollActionFailedToast(detail.safeDetail);
          return;
        }
        if (detail.pollId !== pollId || detail.optionVoters.length === 0 ||
          detail.nextOffset < offset || (detail.hasMore && detail.nextOffset === offset)) {
          this.pollDetailError = MeetingStrings.pollActionFailedToast('invalid_response');
          return;
        }
        this.pollDetailOptionVoters = detail.optionVoters.map((voters: Array<string>, index: number): Array<string> =>
          Array.from(new Set<string>((this.pollDetailOptionVoters[index] ?? []).concat(voters))));
        this.pollDetailLoaded = true;
        this.pollDetailOffset = detail.nextOffset;
        this.pollDetailHasMore = detail.hasMore;
      })
      .catch((err: Object) => {
        if (request !== this.pollDetailRequest || engine !== this.meetingEngine) return;
        CohavoraLogger.warn(LOG_TAG, 'requestPollDetail', err);
        this.pollDetailLoading = false;
        this.pollDetailError = MeetingStrings.pollActionFailedToast('dispatch_failed');
      });
  }

  private dismissSheet(): void {
    if (this.activeSheet === MeetingActiveSheet.MINUTES) {
      this.handleMinutesSheetClosed();
    }
    if (this.activeSheet === MeetingActiveSheet.SIP_DTMF) {
      this.dtmfMaskedText = '';
    }
    if (this.activeSheet === MeetingActiveSheet.POLLS) this.clearPollDetail();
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

  private activeSheetHeight(): SheetSize | Length {
    if (this.activeSheet === MeetingActiveSheet.LEAVE_CONFIRM ||
      this.activeSheet === MeetingActiveSheet.POLLS ||
      this.activeSheet === MeetingActiveSheet.QOS_DRAWER) {
      return SheetSize.FIT_CONTENT;
    }
    if (this.activeSheet === MeetingActiveSheet.CHAT) {
      return this.landscapeLocked ? '82%' : '70%';
    }
    if (this.activeSheet === MeetingActiveSheet.MORE) {
      return this.landscapeLocked ? SheetSize.LARGE : '68%';
    }
    if (this.activeSheet === MeetingActiveSheet.VIDEO_EFFECTS) {
      return this.landscapeLocked ? '72%' : '58%';
    }
    if (
      this.activeSheet === MeetingActiveSheet.AUDIO_ROUTE ||
      this.activeSheet === MeetingActiveSheet.E2EE_RECOVER ||
      this.activeSheet === MeetingActiveSheet.SIP_DTMF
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
    } else if (this.activeSheet === MeetingActiveSheet.SIP_DTMF) {
      this.renderSipDtmfSheet()
    } else if (this.activeSheet === MeetingActiveSheet.MINUTES) {
      this.renderMinutesSheet()
    } else if (this.activeSheet === MeetingActiveSheet.QOS_DRAWER) {
      this.renderQosDrawerSheet()
    } else if (this.activeSheet === MeetingActiveSheet.POLLS) {
      PollSheet({
        themeMode: this.themeMode,
        polls: this.pollCards,
        localIsHost: this.pollLocalIsHost,
        localIsAuthority: this.pollLocalIsAuthority,
        busy: this.pollActionBusy,
        statusBanner: this.pollStatusBanner,
        detailPollId: this.pollDetailPollId,
        detailOptionVoters: this.pollDetailOptionVoters.map((voters: Array<string>): Array<string> =>
          voters.map((id: string): string => this.findParticipantName(id))),
        detailError: this.pollDetailError,
        detailHasMore: this.pollDetailHasMore,
        detailLoaded: this.pollDetailLoaded,
        onCloseDetail: () => { this.clearPollDetail(); },
        detailLoading: this.pollDetailLoading,
        strings: MeetingStrings.pollUiStrings(),
        onCreatePoll: (spec: PollCreateDraftSpec) => {
          if (this.meetingEngine === null) {
            return;
          }
          this.pollActionBusy = true;
          this.pollStatusBanner = '';
          this.meetingEngine.getDanmakuPollController().createPollAsync({
            title: spec.title,
            options: spec.options,
            choiceMode: spec.choiceMode,
            minChoices: spec.minChoices,
            maxChoices: spec.maxChoices,
            anonymous: spec.anonymous,
            allowChangeVote: spec.allowChangeVote,
            visibility: spec.visibility,
            durationSec: spec.durationSec,
            publishOnClose: spec.publishOnClose
          }).then((outcome: PollActionOutcome) => {
            this.pollActionBusy = false;
            if (!outcome.ok) {
              this.pollStatusBanner = MeetingStrings.pollActionFailedToast(outcome.safeDetail);
            }
          });
        },
        onSubmitVote: (pollId: string, optionIndices: Array<number>) => {
          if (this.meetingEngine === null) {
            return;
          }
          this.pollActionBusy = true;
          this.pollStatusBanner = '';
          this.meetingEngine.getDanmakuPollController().castVoteAsync(pollId, optionIndices)
            .then((outcome: PollActionOutcome) => {
              this.pollActionBusy = false;
              if (!outcome.ok) {
                this.pollStatusBanner = MeetingStrings.pollActionFailedToast(outcome.safeDetail);
              }
            });
        },
        onManageAction: (pollId: string, actionKind: number) => {
          if (this.meetingEngine === null) {
            return;
          }
          this.pollActionBusy = true;
          this.pollStatusBanner = '';
          this.meetingEngine.getDanmakuPollController().managePollAsync(pollId, actionKind)
            .then((outcome: PollActionOutcome) => {
              this.pollActionBusy = false;
              if (!outcome.ok) {
                this.pollStatusBanner = MeetingStrings.pollActionFailedToast(outcome.safeDetail);
              }
            });
        },
        onRequestDetail: (pollId: string) => {
          this.requestPollDetailPage(pollId);
        },
        onGenerateExportSnapshot: (pollId: string, format: number): string => {
          if (this.meetingEngine === null) {
            return '';
          }
          const res = this.meetingEngine.getDanmakuPollController().exportPollSnapshot(pollId, format);
          return res.status === 0 ? res.content : '';
        },
        onExportResult: (_ok: boolean, message: string) => {
          if (message.length > 0) {
            this.showTempToast(message);
          }
        },
        onClose: () => {
          this.dismissSheet();
        }
      })
    } else if (this.activeSheet === MeetingActiveSheet.VIDEO_EFFECTS) {
      VideoEffectsSheet({
        themeMode: this.themeMode,
        config: this.mediaEffectsConfig,
        virtualBgPresets: this.mediaEffectsPresets,
        pluginCatalog: this.mediaEffectsPlugins,
        schemaControls: this.mediaEffectsSchemaControls,
        e2eeRequired: this.mediaEffectsE2eeRequired,
        e2eeBlockedPluginId: this.mediaEffectsE2eeBlockedId,
        statusMessage: this.mediaEffectsStatusMessage,
        strings: MeetingStrings.videoEffectsSheetStrings(),
        onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => {
          this.handleSelectVirtualBgPreset(preset);
        },
        onAddCustomVirtualBg: (sandboxPath: string, title: string) => {
          if (this.meetingEngine !== null) {
            const fxCtrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
            const added: VirtualBackgroundPresetUi | null = fxCtrl.addCustomVirtualBackground(sandboxPath, title);
            if (added !== null) {
              fxCtrl.selectVirtualBackgroundPreset(added);
            }
          }
        },
        onRemoveCustomVirtualBg: (presetId: string) => {
          this.meetingEngine?.getMediaEffectsController().removeCustomVirtualBackground(presetId);
        },
        onUpdateConfig: (nextConfig: VideoEffectsConfigState) => {
          if (this.meetingEngine !== null) {
            this.meetingEngine.getMediaEffectsController().setVideoEffectConfig(
              this.toNativeVideoConfig(nextConfig)
            );
          }
        },
        onResetBeauty: () => {
          this.meetingEngine?.getMediaEffectsController().resetBeauty();
        },
        onResetReshape: () => {
          this.meetingEngine?.getMediaEffectsController().resetReshape();
        },
        onResetAll: () => {
          this.meetingEngine?.getMediaEffectsController().resetAllVideoEffects();
        },
        onSetPluginActive: (pluginId: string, active: boolean) => {
          this.meetingEngine?.getMediaEffectsController().setPluginActive(pluginId, active);
        },
        onInspectPluginSchema: (pluginId: string) => {
          this.meetingEngine?.getMediaEffectsController().loadSchema(pluginId);
        },
        onUpdateSchemaValue: (path: string, rawValue: string) => {
          this.handleUpdateVideoSchemaValue(path, rawValue);
        },
        onClose: () => {
          this.dismissSheet();
        }
      })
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
        Row({ space: 4 }) {
          Column({ space: 1 }) {
            Row({ space: 4 }) {
              Text(
                this.meetingState.title.length > 0
                  ? this.meetingState.title
                  : MeetingStrings.noMeetingTitle()
              )
                .id(CohavoraTestTags.MEETING_TITLE)
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .maxLines(1)
                .layoutWeight(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })

              if (this.meetingState.e2eeEnabled) {
                SymbolGlyph($r('sys.symbol.lock_shield_fill'))
                  .fontSize(12)
                  .fontColor(['#FF4ADE80'])
                  .accessibilityText(MeetingStrings.e2eeActive())
              }

              if (this.raisedHandCount() > 0) {
                Row({ space: 4 }) {
                  SymbolGlyph($r('sys.symbol.hand_raised_fingers_spread'))
                    .fontSize(11)
                    .fontColor(['#FF0B111A'])
                    .renderingStrategy(SymbolRenderingStrategy.SINGLE)
                    .accessibilityLevel('no')
                  Text(String(this.raisedHandCount()))
                    .fontSize(10)
                    .fontWeight(FontWeight.Bold)
                    .fontColor('#FF0B111A')
                }
                .padding({ left: 4, right: 4, top: 1, bottom: 1 })
                .borderRadius(999)
                .backgroundColor('#FFF59E0B')
                .accessibilityText(MeetingStrings.raisedHandCount(this.raisedHandCount()))
                .onClick(() => {
                  this.openSheet(MeetingActiveSheet.PARTICIPANTS);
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

            Row({ space: 4 }) {
              Text(this.meetingTopSubtitle())
                .id(CohavoraTestTags.MEETING_SUBTITLE)
                .fontSize(10)
                .fontColor(this.meetingState.connected && !this.meetingState.reconnecting
                  ? '#FFCBD5E1' : '#FFFBBF24')
                .maxLines(1)
                .layoutWeight(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })

              if (this.userSettings.showNetworkHud && this.meetingState.connected && !this.meetingState.reconnecting) {
                Text(this.qosText.length > 0 ? this.qosText : 'QoS')
                  .id('cohavora_meeting_qos_pill')
                  .fontSize(9)
                  .fontColor(this.qosHudColor())
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                  .constraintSize({ maxWidth: '76%' })
                  .onClick(() => {
                    if (this.meetingEngine !== null) {
                      this.applyQosSnapshot(this.meetingEngine.getLatestQos());
                    }
                    this.openSheet(MeetingActiveSheet.QOS_DRAWER);
                  })
              }
            }
            .width('100%')
          }
          .alignItems(HorizontalAlign.Start)
          .layoutWeight(1)
          .clip(true)

          if (!this.hasActiveShareStage()) {
            this.meetingTopAction('\u25A6', MeetingStrings.layoutLabel(this.effectiveVideoLayout()),
              () => { this.cycleVideoLayout(); })
          }

          this.meetingTopAction('\u21BB', MeetingStrings.landscapeBtn(this.landscapeLocked), () => {
            this.autoRotatedByGravity = false;
            this.setLandscapeLocked(!this.landscapeLocked);
          }, this.landscapeLocked)
          this.meetingTopAction('\u25A3', MeetingStrings.manualPipBtn(), () => { this.onRequestManualPip(); })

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
                  this.currentPagerIndex = 0;
                }
              })
          }

          Button(MeetingStrings.leave())
            .id(CohavoraTestTags.MEETING_LEAVE_BTN)
            .accessibilityText(AppStrings.get('a11y_meeting_leave'))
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
          left: 10,
          right: 10,
          top: this.topAvoidInsetVp + 3,
          bottom: 3
        })
        .constraintSize({ minHeight: this.topAvoidInsetVp + 46 })
        .backgroundColor('#DA101721')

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
            this.syncRemoteControlViewport();
            this.pushViewportPlan();
          })
          .width('100%')
          .height('100%')
          .onAreaChange((_oldArea: Area, newArea: Area) => {
            const w: number = Number(newArea.width);
            const h: number = Number(newArea.height);
            if (this.syncStageMetrics(w, h)) {
              this.syncGridPages(this.meetingState.participants);
              this.pushViewportPlan();
            }
          })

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

          DanmakuStageOverlay({
            items: this.danmakuRenderItems,
            localVisible: this.danmakuPolicy.localVisible,
            safeTopInsetVp: 12,
            onViewportChanged: (
              widthVp: number,
              heightVp: number,
              trackCount: number,
              safeTopInsetVp: number
            ) => {
              this.meetingEngine?.getDanmakuPollController().updateViewport(
                widthVp,
                heightVp,
                trackCount,
                safeTopInsetVp
              );
            },
            onItemsExpired: () => {
              this.meetingEngine?.getDanmakuPollController().pruneExpiredItems();
            }
          })

          if (this.captionBarVisible && this.meetingState.captionSettings.enabled && this.transcriptSegments.length > 0) {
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
              .hitTestBehavior(this.handToastAction ? HitTestMode.Default : HitTestMode.None)
              .onClick(() => {
                if (this.handToastAction) {
                  this.toastBannerText = '';
                  this.openSheet(MeetingActiveSheet.PARTICIPANTS);
                }
              })
          }

          if (this.meetingState.screenShareEnabled && this.shareOptions.floatingBar) {
            ShareFloatingOverlayBar({
              isPaused: this.sharePaused,
              audioEnabled: this.shareOptions.captureSystemAudio,
              elapsedMs: this.shareElapsedMs,
              annotationLabel: MeetingStrings.annotateBtn(),
              onOpenAnnotation: () => { this.onOpenSubWindowAnnotation(); },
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
            a11yText: AppStrings.get('a11y_meeting_mic'),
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
            a11yText: AppStrings.get('a11y_meeting_camera'),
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
            a11yText: AppStrings.get('a11y_meeting_share'),
            onTap: () => {
              this.handleShareButtonClick();
            }
          })
          .layoutWeight(1)

          MeetingDockButton({
            tag: CohavoraTestTags.MEETING_CHAT_BTN,
            label: MeetingStrings.chat(),
            active: this.sheetVisible && this.activeSheet === MeetingActiveSheet.CHAT,
            danger: false,
            badgeCount: this.unreadChatCount,
            a11yText: AppStrings.get('a11y_meeting_chat'),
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
            badgeCount: this.raisedHandCount() + this.pollActiveUnvotedCount,
            a11yText: AppStrings.get('a11y_btn_more'),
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
          isLandscape: this.landscapeLocked,
          meetingEngine: this.meetingEngine,
          onToggleLandscape: (landscape: boolean) => {
            this.setLandscapeLocked(landscape);
          },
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
      dragBar: this.activeSheet !== MeetingActiveSheet.VIDEO_EFFECTS,
      showClose: false,
      maskColor: this.activeSheet === MeetingActiveSheet.VIDEO_EFFECTS ? '#1A000000' : '#33000000',
      preferType: SheetType.BOTTOM,
      backgroundColor: paletteForMode(this.themeMode).surface,
      onDisappear: () => {
        if (this.activeSheet === MeetingActiveSheet.MINUTES) {
          this.handleMinutesSheetClosed();
        }
        if (this.activeSheet === MeetingActiveSheet.POLLS) this.clearPollDetail();
        this.sheetVisible = false;
        this.activeSheet = MeetingActiveSheet.NONE;
        this.stopShareTicker();
        this.resolvePendingSheetDismiss();
      }
    })
  }
}
