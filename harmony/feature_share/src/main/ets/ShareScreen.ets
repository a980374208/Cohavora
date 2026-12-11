// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import {
  AppearanceMode,
  AppLocale,
  AppStrings,
  QosMetricsSnapshot,
  RemoteControlPhase,
  RemoteControlRole,
  RemoteControlSessionState,
  ViewportTransformState,
  createEmptyQosSnapshot,
  createIdleRemoteControlState
} from 'core_model';
import {
  KernelTrackSource
} from 'core_kernel';
import {
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraHeroCard,
  CohavoraOutlineButton,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  CohavoraTestTags,
  StatusBadgePill,
  StatusBadgeTone,
  ZoomableShareViewportContainer,
  paletteForMode
} from 'core_designsystem';
import {
  NativeVideoXComponent
} from 'core_media';
import {
  ShareProtectionOptions,
  copyShareProtectionOptions,
  createDefaultShareProtectionOptions
} from './ScreenShareSheets';
import { ShareStrings } from './ShareStrings';

export const TOPIC_REMOTE_CONTROL: string = 'cohavora.remote-control.v2';

@Component
export struct ShareScreen {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;

  @Prop roomHandle: number = 0;
  @Prop meetingTitle: string = '';
  @Prop @Watch('onMeetingReadyChanged') inMeeting: boolean = false;
  @Prop @Watch('onMeetingReadyChanged') roomConnected: boolean = false;
  @Prop canParticipantsShare: boolean = true;
  @Prop isHost: boolean = false;
  @Prop isLocalSharing: boolean = false;
  @Prop isPaused: boolean = false;
  @Prop capturedContentVisible: boolean = true;
  @Prop elapsedMs: number = 0;
  @Prop @Watch('onRemoteSharerChanged') remoteSharerId: string = '';
  @Prop remoteSharerName: string = '';
  @Prop remoteShareTrackSid: string = '';
  @Prop landscapeRequested: boolean = false;
  @Prop @Watch('onAutoLaunchNonceChanged') autoLaunchNonce: number = 0;
  @Prop options: ShareProtectionOptions = createDefaultShareProtectionOptions();
  @Prop remoteControlState: RemoteControlSessionState = createIdleRemoteControlState();
  @Prop remoteControlStatusNotice: string = '';
  @Prop qosStats: QosMetricsSnapshot = createEmptyQosSnapshot();

  @State consoleViewMode: 'auto' | 'remote' | 'local' = 'auto';
  @State selectedShareSource: 'screen' | 'whiteboard' = 'screen';
  @State viewportScale: number = 1.0;
  @State viewportWidth: number = 1;
  @State viewportHeight: number = 1;
  @State remoteTextInput: string = '';
  @State lastControlEcho: string = '';
  private hadRemoteSharer: boolean = false;
  private lastHandledAutoLaunchNonce: number = 0;
  private lastDragY: number = 0;
  private pendingScrollDy: number = 0;
  private lastControlEchoMs: number = 0;

  onBack: () => void = () => {};
  onStartShare: (next: ShareProtectionOptions) => void = (_n: ShareProtectionOptions) => {};
  onStopShare: () => void = () => {};
  onTogglePause: () => void = () => {};
  onSwitchShareSource?: () => void;
  onOptionsChange: (next: ShareProtectionOptions) => void = (_n: ShareProtectionOptions) => {};
  onToggleRotate: () => void = () => {};
  onOpenWhiteboard: () => void = () => {};
  onRequestRemoteControl: () => void = () => {};
  onReleaseRemoteControl: () => void = () => {};
  onSendRemoteControlPayload: (payload: ArrayBuffer) => void = (_buf: ArrayBuffer) => {};
  onRemoteControlTap?: (nx: number, ny: number, button: number) => void;
  onRemoteControlScroll?: (nx: number, ny: number, delta: number) => void;
  onRemoteControlMove?: (nx: number, ny: number) => void;
  onRemoteControlButton?: (nx: number, ny: number, button: number, down: boolean) => void;
  onRemoteControlKey?: (code: number, down: boolean) => void;

  aboutToAppear(): void {
    this.hadRemoteSharer = this.remoteSharerId.trim().length > 0;
    this.tryAutoLaunchShare();
  }

  aboutToDisappear(): void {
  }

  onAutoLaunchNonceChanged(): void {
    this.tryAutoLaunchShare();
  }

  onMeetingReadyChanged(): void {
    this.tryAutoLaunchShare();
  }

  onRemoteSharerChanged(): void {
    const hasRemote: boolean = this.remoteSharerId.trim().length > 0;
    if (hasRemote) {
      this.hadRemoteSharer = true;
    } else if (this.hadRemoteSharer && !this.isLocalSharing && this.consoleViewMode !== 'local') {
      this.consoleViewMode = 'remote';
    }
  }

  private isMeetingReady(): boolean {
    return this.inMeeting && this.roomConnected;
  }

  private hasSharePermission(): boolean {
    return this.isHost || this.canParticipantsShare;
  }

  private canLaunchShareOrBoard(): boolean {
    return this.isMeetingReady() && this.hasSharePermission();
  }

  private tryAutoLaunchShare(): void {
    if (this.autoLaunchNonce <= 0 || this.autoLaunchNonce === this.lastHandledAutoLaunchNonce) {
      return;
    }
    if (this.isLocalSharing || !this.canLaunchShareOrBoard()) {
      return;
    }
    this.lastHandledAutoLaunchNonce = this.autoLaunchNonce;
    this.onStartShare(copyShareProtectionOptions(this.options));
  }

  private isWatchingTabActive(): boolean {
    if (this.consoleViewMode === 'local') {
      return false;
    }
    if (this.consoleViewMode === 'remote') {
      return true;
    }
    return !this.isLocalSharing && this.remoteSharerId.trim().length > 0;
  }

  private hasRemoteWatchingTarget(): boolean {
    return this.isWatchingTabActive() && this.remoteSharerId.trim().length > 0;
  }

  private isRemoteControlActive(): boolean {
    return this.remoteControlState.phase === RemoteControlPhase.ACTIVE &&
      this.remoteControlState.role === RemoteControlRole.VIEWER_CONTROLLER;
  }

  private isRemoteControlBusyOrActive(): boolean {
    return this.remoteControlState.phase === RemoteControlPhase.ACTIVE ||
      this.remoteControlState.phase === RemoteControlPhase.REQUESTING ||
      this.remoteControlState.phase === RemoteControlPhase.PENDING_APPROVAL;
  }

  private clampNorm(v: number): number {
    if (v < 0) {
      return 0;
    }
    if (v > 1) {
      return 1;
    }
    return v;
  }

  private updateControlEcho(nx: number, ny: number): void {
    const nowMs: number = Date.now();
    if (nowMs - this.lastControlEchoMs >= 200) {
      this.lastControlEchoMs = nowMs;
      this.lastControlEcho = `(${this.clampNorm(nx).toFixed(2)}, ${this.clampNorm(ny).toFixed(2)})`;
    }
  }

  private dispatchTap(nx: number, ny: number, button: number): void {
    const cx: number = this.clampNorm(nx);
    const cy: number = this.clampNorm(ny);
    if (this.onRemoteControlTap !== undefined) {
      this.onRemoteControlTap(cx, cy, button);
    }
    this.updateControlEcho(cx, cy);
  }

  private dispatchScroll(nx: number, ny: number, delta: number): void {
    if (delta === 0) {
      return;
    }
    const cx: number = this.clampNorm(nx);
    const cy: number = this.clampNorm(ny);
    if (this.onRemoteControlScroll !== undefined) {
      this.onRemoteControlScroll(cx, cy, Math.round(delta));
    }
    this.updateControlEcho(cx, cy);
  }

  private updateOptionField(
    audio: boolean,
    privacy: boolean,
    callProtect: boolean,
    floating: boolean,
    highClarity: boolean
  ): void {
    const next: ShareProtectionOptions = {
      captureSystemAudio: audio,
      privacyMode: privacy,
      callProtection: callProtect,
      floatingBar: floating,
      highClarity: highClarity,
      skipPromptNextTime: this.options.skipPromptNextTime
    };
    this.onOptionsChange(next);
  }

  @Builder
  private renderRemoteShareContent() {
    Stack({ alignContent: Alignment.TopEnd }) {
      NativeVideoXComponent({
        roomHandle: this.roomHandle,
        participantIdentity: this.remoteSharerId,
        trackSid: this.remoteShareTrackSid,
        trackSource: KernelTrackSource.SCREEN_SHARE,
        surfaceComponentId: `cohavora_share_remote_${this.remoteSharerId}`,
        mirrorHorizontal: false,
        placeholderColor: '#FF0B111A'
      })
      .width('100%')
      .height('100%')

      if (this.isRemoteControlActive()) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor('transparent')
          .onClick((event: ClickEvent) => {
            const w: number = Math.max(1, this.viewportWidth);
            const h: number = Math.max(1, this.viewportHeight);
            const nx: number = event.x / w;
            const ny: number = event.y / h;
            this.dispatchTap(nx, ny, 1);
          })
          .gesture(
            PanGesture({ fingers: 1 })
              .onActionStart((event: GestureEvent) => {
                this.lastDragY = event.offsetY;
                this.pendingScrollDy = 0;
              })
              .onActionUpdate((event: GestureEvent) => {
                const dy: number = event.offsetY - this.lastDragY;
                this.lastDragY = event.offsetY;
                this.pendingScrollDy += dy;
                const delta: number = Math.round(this.pendingScrollDy * 4);
                if (delta !== 0) {
                  this.pendingScrollDy = 0;
                  const w: number = Math.max(1, this.viewportWidth);
                  const h: number = Math.max(1, this.viewportHeight);
                  let nx: number = 0.5;
                  let ny: number = 0.5;
                  if (event.fingerList.length > 0) {
                    nx = event.fingerList[0].localX / w;
                    ny = event.fingerList[0].localY / h;
                  }
                  this.dispatchScroll(nx, ny, delta);
                }
              })
              .onActionEnd((event: GestureEvent) => {
                const delta: number = Math.round(this.pendingScrollDy * 4);
                this.pendingScrollDy = 0;
                if (delta !== 0) {
                  const w: number = Math.max(1, this.viewportWidth);
                  const h: number = Math.max(1, this.viewportHeight);
                  let nx: number = 0.5;
                  let ny: number = 0.5;
                  if (event.fingerList.length > 0) {
                    nx = event.fingerList[0].localX / w;
                    ny = event.fingerList[0].localY / h;
                  }
                  this.dispatchScroll(nx, ny, delta);
                }
              })
          )
      }
    }
    .width('100%')
    .height('100%')
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const w: number = Number(newSize.width);
      const h: number = Number(newSize.height);
      if (w > 0 && h > 0) {
        this.viewportWidth = w;
        this.viewportHeight = h;
      }
    })
  }

  @Builder
  private renderRemoteWatchEmptyCard() {
    Column() {
      CohavoraCard({ cardPadding: 24 }) {
        Column({ space: 12 }) {
          StatusBadgePill({
            text: this.hadRemoteSharer
              ? ShareStrings.remoteShareEndedBadge()
              : ShareStrings.statusStandby(),
            tone: StatusBadgeTone.NEUTRAL
          })

          Text(
            this.hadRemoteSharer
              ? ShareStrings.remoteShareEndedTitle()
              : ShareStrings.watchTabEmptyTitle()
          )
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
            .textAlign(TextAlign.Center)

          Text(
            this.hadRemoteSharer
              ? ShareStrings.remoteShareEndedDesc()
              : ShareStrings.watchTabEmptyDesc()
          )
            .fontSize(13)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .textAlign(TextAlign.Center)
            .lineHeight(20)

          CohavoraOutlineButton({
            label: ShareStrings.returnLocalConsole(),
            onAction: () => {
              this.consoleViewMode = 'local';
            }
          })
            .padding({ top: 6 })
        }
        .width('100%')
        .alignItems(HorizontalAlign.Center)
      }
    }
    .width('100%')
    .layoutWeight(1)
    .justifyContent(FlexAlign.Center)
  }

  @Builder
  private renderRemoteWatchStage() {
    if (this.remoteSharerId.trim().length === 0) {
      this.renderRemoteWatchEmptyCard()
    } else {
      Column({ space: 12 }) {
      Stack({ alignContent: Alignment.TopStart }) {
        ZoomableShareViewportContainer({
          zoomEnabled: !this.isRemoteControlActive(),
          stageTag: CohavoraTestTags.MEETING_SHARE_VIEWPORT,
          onTransformChanged: (state: ViewportTransformState) => {
            this.viewportScale = state.scale;
          },
          content: () => {
            this.renderRemoteShareContent();
          }
        })
        .width('100%')
        .height('100%')
        .borderRadius(18)
        .clip(true)

        Row({ space: 8 }) {
          StatusBadgePill({
            text: `${this.viewportScale.toFixed(1)}x`,
            tone: StatusBadgeTone.ACCENT,
            pillTag: CohavoraTestTags.MEETING_SHARE_ZOOM_BADGE
          })

          Button(ShareStrings.rotateViewport())
            .id(CohavoraTestTags.MEETING_ROTATE_BTN)
            .height(28)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#AA111824')
            .borderRadius(999)
            .border({ width: 1, color: '#33FFFFFF' })
            .onClick(() => {
              this.onToggleRotate();
            })

          if (this.lastControlEcho.length > 0 && this.isRemoteControlActive()) {
            StatusBadgePill({
              text: this.lastControlEcho,
              tone: StatusBadgeTone.SUCCESS
            })
          }
        }
        .padding(12)
      }
      .width('100%')
      .layoutWeight(1)
      .backgroundColor('#FF090E16')
      .borderRadius(18)

      CohavoraCard({ cardPadding: 12 }) {
        Column({ space: 10 }) {
          Row({ space: 10 }) {
            Column({ space: 2 }) {
              Text(ShareStrings.remoteControlTitle())
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor(paletteForMode(this.themeMode).text)
              Text(
                this.isRemoteControlActive()
                  ? ShareStrings.remoteControlActive()
                  : (this.remoteControlStatusNotice.length > 0
                      ? this.remoteControlStatusNotice
                      : (this.remoteControlState.phase === RemoteControlPhase.REQUESTING ||
                         this.remoteControlState.phase === RemoteControlPhase.PENDING_APPROVAL
                          ? AppStrings.get('remote_control_requested')
                          : ShareStrings.remoteControlIdle()))
              )
                .fontSize(12)
                .fontColor(
                  this.remoteControlStatusNotice.length > 0 && !this.isRemoteControlBusyOrActive()
                    ? paletteForMode(this.themeMode).warning
                    : paletteForMode(this.themeMode).textSub
                )
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)

            Button(ShareStrings.rotateViewport())
              .height(34)
              .fontSize(11)
              .fontColor(paletteForMode(this.themeMode).text)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(999)
              .onClick(() => {
                this.onToggleRotate();
              })

            Button(
              this.isRemoteControlBusyOrActive()
                ? ShareStrings.releaseRemoteControl()
                : ShareStrings.requestRemoteControl()
            )
              .height(34)
              .fontSize(12)
              .fontColor(
                this.isRemoteControlBusyOrActive()
                  ? '#FFFFFFFF'
                  : paletteForMode(this.themeMode).onAccent
              )
              .backgroundColor(
                this.isRemoteControlBusyOrActive()
                  ? paletteForMode(this.themeMode).danger
                  : paletteForMode(this.themeMode).accent
              )
              .borderRadius(999)
              .onClick(() => {
                if (this.isRemoteControlBusyOrActive()) {
                  this.onReleaseRemoteControl();
                } else {
                  this.onRequestRemoteControl();
                }
              })
          }
          .width('100%')

          if (this.isRemoteControlActive()) {
            Row({ space: 8 }) {
              TextInput({
                placeholder: ShareStrings.sendTextPlaceholder(),
                text: this.remoteTextInput
              })
                .layoutWeight(1)
                .height(38)
                .fontSize(13)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
                .borderRadius(12)
                .onChange((val: string) => {
                  this.remoteTextInput = val;
                })

              Button(ShareStrings.sendKeyText())
                .height(38)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).onAccent)
                .backgroundColor(paletteForMode(this.themeMode).accent)
                .borderRadius(12)
                .onClick(() => {
                  const txt: string = this.remoteTextInput;
                  if (txt.length > 0) {
                    if (this.onRemoteControlKey !== undefined) {
                      for (let idx: number = 0; idx < txt.length; idx++) {
                        const code: number = txt.charCodeAt(idx);
                        this.onRemoteControlKey(code, true);
                        this.onRemoteControlKey(code, false);
                      }
                    }
                    this.remoteTextInput = '';
                  }
                })

              Button('Enter')
                .height(38)
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).text)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
                .borderRadius(12)
                .onClick(() => {
                  if (this.onRemoteControlKey !== undefined) {
                    this.onRemoteControlKey(13, true);
                    this.onRemoteControlKey(13, false);
                  }
                })
            }
            .width('100%')
          }
        }
        .width('100%')
      }
    }
    .width('100%')
    .layoutWeight(1)
    }
  }

  @Builder
  private renderLocalShareConsole() {
    Scroll() {
      Column({ space: 14 }) {
        CohavoraHeroCard({ cardPadding: 18 }) {
          Column({ space: 12 }) {
            Row({ space: 10 }) {
              StatusBadgePill({
                text: this.isLocalSharing
                  ? (this.isPaused ? ShareStrings.statusPaused() : ShareStrings.statusSharing())
                  : ShareStrings.statusStandby(),
                tone: this.isLocalSharing
                  ? (this.isPaused ? StatusBadgeTone.WARNING : StatusBadgeTone.SUCCESS)
                  : StatusBadgeTone.ACCENT
              })

              if (this.isLocalSharing) {
                StatusBadgePill({
                  text: AppLocale.formatDurationMs(this.elapsedMs),
                  tone: StatusBadgeTone.NEUTRAL
                })
              }
            }
            .width('100%')

            Text(this.meetingTitle.length > 0 ? this.meetingTitle : ShareStrings.title())
              .fontSize(20)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            Row({ space: 8 }) {
              StatusBadgePill({
                text: this.options.captureSystemAudio ? ShareStrings.audioOnShort() : ShareStrings.audioOffShort(),
                tone: this.options.captureSystemAudio ? StatusBadgeTone.SUCCESS : StatusBadgeTone.NEUTRAL
              })
              if (this.options.privacyMode) {
                StatusBadgePill({
                  text: ShareStrings.privacyOnShort(),
                  tone: StatusBadgeTone.ACCENT
                })
              }
            }
            .width('100%')

            if (this.isLocalSharing) {
              Row({ space: 10 }) {
                Button(this.isPaused ? ShareStrings.resumeShare() : ShareStrings.pauseShare())
                  .id(CohavoraTestTags.SHARE_CONSOLE_PAUSE_BTN)
                  .layoutWeight(1)
                  .height(44)
                  .fontSize(13)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(paletteForMode(this.themeMode).text)
                  .backgroundColor(paletteForMode(this.themeMode).surface)
                  .borderRadius(14)
                  .onClick(() => {
                    this.onTogglePause();
                  })

                Button(this.options.captureSystemAudio ? ShareStrings.audioOnShort() : ShareStrings.audioOffShort())
                  .id(CohavoraTestTags.SHARE_CONSOLE_AUDIO_TOGGLE_BTN)
                  .layoutWeight(1)
                  .height(44)
                  .fontSize(13)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(paletteForMode(this.themeMode).text)
                  .backgroundColor(paletteForMode(this.themeMode).surface)
                  .borderRadius(14)
                  .onClick(() => {
                    this.updateOptionField(
                      !this.options.captureSystemAudio,
                      this.options.privacyMode,
                      this.options.callProtection,
                      this.options.floatingBar,
                      this.options.highClarity
                    );
                  })
              }
              .width('100%')

              if (this.isLocalSharing && !this.capturedContentVisible && !this.isPaused) {
                Row({ space: 8 }) {
                  Circle({ width: 8, height: 8 })
                    .fill(paletteForMode(this.themeMode).warning)
                  Text(AppStrings.get('share_content_hidden_banner'))
                    .fontSize(12)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(paletteForMode(this.themeMode).warning)
                    .layoutWeight(1)
                }
                .id(CohavoraTestTags.SHARE_CONSOLE_HIDDEN_BANNER)
                .width('100%')
                .padding({ left: 12, right: 12, top: 8, bottom: 8 })
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).warningSoft)
              }

              if (deviceInfo.sdkApiVersion >= 22 && this.onSwitchShareSource !== undefined) {
                CohavoraOutlineButton({
                  label: ShareStrings.switchShareSource(),
                  onAction: () => {
                    this.onSwitchShareSource?.();
                  }
                })
              }

              CohavoraPrimaryButton({
                label: ShareStrings.stopSharing(),
                danger: true,
                btnTag: CohavoraTestTags.SHARE_CONSOLE_STOP_BTN,
                onAction: () => {
                  this.onStopShare();
                }
              })
            } else {
              if (!this.canLaunchShareOrBoard()) {
                Row({ space: 8 }) {
                  Circle({ width: 8, height: 8 })
                    .fill(paletteForMode(this.themeMode).warning)
                  Text(
                    !this.isMeetingReady()
                      ? AppStrings.get('error_share_requires_meeting')
                      : AppStrings.get('share_host_permission_denied')
                  )
                    .fontSize(12)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(paletteForMode(this.themeMode).warning)
                    .layoutWeight(1)
                }
                .width('100%')
                .padding({ left: 12, right: 12, top: 10, bottom: 10 })
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).warningSoft)
              }

              CohavoraPrimaryButton({
                label: ShareStrings.startSharing(),
                enabledState: this.canLaunchShareOrBoard(),
                btnTag: CohavoraTestTags.SHARE_CONSOLE_START_BTN,
                onAction: () => {
                  if (this.canLaunchShareOrBoard()) {
                    this.onStartShare(copyShareProtectionOptions(this.options));
                  }
                }
              })
            }
          }
          .width('100%')
        }

        CohavoraCard({ cardPadding: 16 }) {
          Column({ space: 10 }) {
            Text(ShareStrings.sourceSectionTitle())
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            Row({ space: 8 }) {
              Column({ space: 4 }) {
                Text(ShareStrings.sourceScreenTitle())
                  .fontSize(13)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(
                    this.selectedShareSource === 'screen'
                      ? paletteForMode(this.themeMode).accent
                      : paletteForMode(this.themeMode).text
                  )
                Text(ShareStrings.sourceScreenDesc())
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).textSub)
              }
              .layoutWeight(1)
              .padding(10)
              .borderRadius(12)
              .backgroundColor(
                this.selectedShareSource === 'screen'
                  ? paletteForMode(this.themeMode).accentSoft
                  : paletteForMode(this.themeMode).surfaceAlt
              )
              .onClick(() => {
                this.selectedShareSource = 'screen';
              })

              Column({ space: 4 }) {
                Text(ShareStrings.sourceBoardTitle())
                  .fontSize(13)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(
                    this.selectedShareSource === 'whiteboard'
                      ? paletteForMode(this.themeMode).accent
                      : paletteForMode(this.themeMode).text
                  )
                Text(ShareStrings.sourceBoardDesc())
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).textSub)
              }
              .layoutWeight(1)
              .padding(10)
              .borderRadius(12)
              .enabled(this.canLaunchShareOrBoard())
              .opacity(this.canLaunchShareOrBoard() ? 1.0 : 0.45)
              .backgroundColor(
                this.selectedShareSource === 'whiteboard'
                  ? paletteForMode(this.themeMode).accentSoft
                  : paletteForMode(this.themeMode).surfaceAlt
              )
              .onClick(() => {
                if (this.canLaunchShareOrBoard()) {
                  this.selectedShareSource = 'whiteboard';
                  this.onOpenWhiteboard();
                }
              })
            }
            .width('100%')

            Text(ShareStrings.qualityPresetTitle())
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            Row({ space: 8 }) {
              Button(ShareStrings.qualitySmooth())
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontColor(
                  !this.options.highClarity
                    ? paletteForMode(this.themeMode).onAccent
                    : paletteForMode(this.themeMode).text
                )
                .backgroundColor(
                  !this.options.highClarity
                    ? paletteForMode(this.themeMode).accent
                    : paletteForMode(this.themeMode).surfaceAlt
                )
                .borderRadius(12)
                .onClick(() => {
                  this.updateOptionField(
                    this.options.captureSystemAudio,
                    this.options.privacyMode,
                    this.options.callProtection,
                    this.options.floatingBar,
                    false
                  );
                })

              Button(ShareStrings.qualityClarity())
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontColor(
                  this.options.highClarity
                    ? paletteForMode(this.themeMode).onAccent
                    : paletteForMode(this.themeMode).text
                )
                .backgroundColor(
                  this.options.highClarity
                    ? paletteForMode(this.themeMode).accent
                    : paletteForMode(this.themeMode).surfaceAlt
                )
                .borderRadius(12)
                .onClick(() => {
                  this.updateOptionField(
                    this.options.captureSystemAudio,
                    this.options.privacyMode,
                    this.options.callProtection,
                    this.options.floatingBar,
                    true
                  );
                })
            }
            .width('100%')
          }
          .width('100%')
        }

        if (this.isLocalSharing || this.qosStats.timestampMs > 0) {
          CohavoraCard({ cardPadding: 14 }) {
            Column({ space: 4 }) {
              Text(ShareStrings.qosCardTitle())
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(paletteForMode(this.themeMode).text)
              Text(
                ShareStrings.qosStatLine(
                  `${this.qosStats.videoSendWidth ?? this.qosStats.frameWidth}x${this.qosStats.videoSendHeight ?? this.qosStats.frameHeight}`,
                  Math.round(this.qosStats.encodeFps),
                  Math.round(this.qosStats.outboundBitrateKbps),
                  Math.round(this.qosStats.rttMs)
                )
              )
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).accent)
            }
            .alignItems(HorizontalAlign.Start)
            .width('100%')
          }
        }

        CohavoraCard({ cardPadding: 16 }) {
          Column({ space: 8 }) {
            CohavoraSwitchRow({
              title: ShareStrings.systemAudioTitle(),
              subtitle: ShareStrings.systemAudioDesc(),
              isOn: this.options.captureSystemAudio,
              switchTag: CohavoraTestTags.SHARE_PROTECT_AUDIO_SWITCH,
              onToggle: (v: boolean) => {
                this.updateOptionField(
                  v,
                  this.options.privacyMode,
                  this.options.callProtection,
                  this.options.floatingBar,
                  this.options.highClarity
                );
              }
            })

            CohavoraSwitchRow({
              title: ShareStrings.privacyShieldTitle(),
              subtitle: ShareStrings.privacyShieldDesc(),
              isOn: this.options.privacyMode,
              switchTag: CohavoraTestTags.SHARE_PROTECT_PRIVACY_SWITCH,
              onToggle: (v: boolean) => {
                this.updateOptionField(
                  this.options.captureSystemAudio,
                  v,
                  this.options.callProtection,
                  this.options.floatingBar,
                  this.options.highClarity
                );
              }
            })

            CohavoraSwitchRow({
              title: ShareStrings.callProtectionTitle(),
              subtitle: ShareStrings.callProtectionDesc(),
              isOn: this.options.callProtection,
              switchTag: CohavoraTestTags.SHARE_PROTECT_CALL_SWITCH,
              onToggle: (v: boolean) => {
                this.updateOptionField(
                  this.options.captureSystemAudio,
                  this.options.privacyMode,
                  v,
                  this.options.floatingBar,
                  this.options.highClarity
                );
              }
            })

            CohavoraSwitchRow({
              title: ShareStrings.floatingBarTitle(),
              subtitle: ShareStrings.floatingBarDesc(),
              isOn: this.options.floatingBar,
              switchTag: CohavoraTestTags.SHARE_PROTECT_FLOATING_SWITCH,
              onToggle: (v: boolean) => {
                this.updateOptionField(
                  this.options.captureSystemAudio,
                  this.options.privacyMode,
                  this.options.callProtection,
                  v,
                  this.options.highClarity
                );
              }
            })
          }
          .width('100%')
        }

        CohavoraCard({ cardPadding: 14 }) {
          Column({ space: 6 }) {
            Text(ShareStrings.wirelessTipsTitle())
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
            Text(ShareStrings.wirelessTipsBody())
              .fontSize(12)
              .fontColor(paletteForMode(this.themeMode).textSub)
          }
          .alignItems(HorizontalAlign.Start)
          .width('100%')
        }
      }
      .width('100%')
      .padding({ bottom: 28 })
    }
    .layoutWeight(1)
    .scrollBar(BarState.Off)
  }

  build() {
    Column({ space: 12 }) {
      Row({ space: 10 }) {
        CohavoraOutlineButton({
          label: ShareStrings.back(),
          btnHeight: 36,
          btnTag: CohavoraTestTags.SHARE_CONSOLE_BACK_BTN,
          onAction: () => {
            this.onBack();
          }
        })
        .width(82)

        Column({ space: 2 }) {
          Text(ShareStrings.title())
            .fontSize(18)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
            .maxLines(1)
          Text(
            this.hasRemoteWatchingTarget()
              ? ShareStrings.subtitleRemoteWatching(this.remoteSharerName)
              : ShareStrings.subtitleStandalone()
          )
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .maxLines(1)
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)

        StatusBadgePill({
          text: this.isWatchingTabActive()
            ? (this.remoteSharerId.trim().length > 0
                ? ShareStrings.statusRemoteWatching()
                : ShareStrings.remoteShareEndedBadge())
            : (this.isLocalSharing
                ? (this.isPaused ? ShareStrings.statusPaused() : ShareStrings.statusSharing())
                : ShareStrings.statusStandby()),
          tone: this.isWatchingTabActive()
            ? (this.remoteSharerId.trim().length > 0 ? StatusBadgeTone.ACCENT : StatusBadgeTone.NEUTRAL)
            : (this.isLocalSharing
                ? (this.isPaused ? StatusBadgeTone.WARNING : StatusBadgeTone.SUCCESS)
                : StatusBadgeTone.NEUTRAL)
        })
      }
      .width('100%')
      .padding({ top: Math.max(12, this.topAvoidInsetVp + 8) })

      if (this.inMeeting || this.remoteSharerId.trim().length > 0 || this.consoleViewMode === 'remote') {
        Row({ space: 8 }) {
          Button(ShareStrings.modeWatchRemote())
            .layoutWeight(1)
            .height(34)
            .fontSize(12)
            .fontColor(this.isWatchingTabActive() ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).text)
            .backgroundColor(this.isWatchingTabActive() ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(999)
            .onClick(() => {
              this.consoleViewMode = 'remote';
            })

          Button(ShareStrings.modeLocalConsole())
            .layoutWeight(1)
            .height(34)
            .fontSize(12)
            .fontColor(!this.isWatchingTabActive() ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).text)
            .backgroundColor(!this.isWatchingTabActive() ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(999)
            .onClick(() => {
              this.consoleViewMode = 'local';
            })
        }
        .width('100%')
      }

      if (this.isWatchingTabActive()) {
        this.renderRemoteWatchStage()
      } else {
        this.renderLocalShareConsole()
      }
    }
    .width('100%')
    .height('100%')
    .padding({ left: 16, right: 16, bottom: 16 })
    .backgroundColor(paletteForMode(this.themeMode).bg)
  }
}
