// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { curves } from '@kit.ArkUI';
import { vibrator } from '@kit.SensorServiceKit';
import {
  AppStrings,
  AppearanceMode,
  CallPhase,
  CallSession,
  CallType,
  IncomingCallBannerState
} from 'core_model';
import { KernelTrackSource } from 'core_kernel';
import { JsonFieldReader } from 'core_network';
import {
  AvatarCircle,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraTestTags,
  StatusBadgePill,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { NativeVideoXComponent } from 'core_media';
import { EntryStrings } from './EntryStrings';

@Component
struct CallAvatarPulseRings {
  @State private ring1Scale: number = 1.0;
  @State private ring1Opacity: number = 0.42;
  @State private ring2Scale: number = 1.0;
  @State private ring2Opacity: number = 0.30;
  private ring2TimerId: number = -1;
  private active: boolean = false;

  aboutToAppear(): void {
    this.active = true;
    this.getUIContext().animateTo(
      { duration: 1500, curve: Curve.EaseOut, iterations: -1 },
      () => {
        if (this.active) {
          this.ring1Scale = 1.56;
          this.ring1Opacity = 0.0;
        }
      }
    );
    this.ring2TimerId = setTimeout(() => {
      this.ring2TimerId = -1;
      if (!this.active) {
        return;
      }
      this.getUIContext().animateTo(
        { duration: 1500, curve: Curve.EaseOut, iterations: -1 },
        () => {
          if (this.active) {
            this.ring2Scale = 1.56;
            this.ring2Opacity = 0.0;
          }
        }
      );
    }, 520);
  }

  aboutToDisappear(): void {
    this.active = false;
    if (this.ring2TimerId >= 0) {
      clearTimeout(this.ring2TimerId);
      this.ring2TimerId = -1;
    }
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Circle()
        .width(92)
        .height(92)
        .fill('transparent')
        .stroke('#FF2DD4BF')
        .strokeWidth(2)
        .opacity(this.ring1Opacity)
        .scale({ x: this.ring1Scale, y: this.ring1Scale })

      Circle()
        .width(92)
        .height(92)
        .fill('transparent')
        .stroke('#FF2DD4BF')
        .strokeWidth(1.5)
        .opacity(this.ring2Opacity)
        .scale({ x: this.ring2Scale, y: this.ring2Scale })
    }
    .width(156)
    .height(156)
    .hitTestBehavior(HitTestMode.None)
  }
}

@Component
export struct CallOverlay {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;

  @Prop incomingBanner: IncomingCallBannerState | null = null;
  @Prop callSession: CallSession | null = null;
  @Prop callRoomHandle: number = 0;
  @Prop callMicOn: boolean = true;
  @Prop callSpeakerOn: boolean = true;
  @Prop callCamOn: boolean = true;
  @Prop suppressedByShareProtection: boolean = false;
  @Prop isMeetingInvite: boolean = false;
  @Prop meetingTitle: string = '';
  @Prop e2eeEnabled: boolean = false;

  onAcceptIncoming: (callId: string) => void = (_id: string) => {};
  onDeclineIncoming: (callId: string) => void = (_id: string) => {};
  onHangupCall: () => void = () => {};
  onToggleCallMic: () => void = () => {};
  onToggleCallSpeaker: () => void = () => {};
  onToggleCallCamera: () => void = () => {};

  private triggerTouchHaptic(): void {
    try {
      vibrator.startVibration(
        { type: 'time', duration: 24 },
        { id: 0, usage: 'touch' }
      ).catch((_err: Object) => {});
    } catch (_syncErr) {
    }
  }

  private static hasRecordE2ee(target: Object | null): boolean {
    if (target === null) {
      return false;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(target);
    if (rec === null) {
      return false;
    }
    return (
      JsonFieldReader.bool(rec, 'e2eeEnabled', false) ||
      JsonFieldReader.bool(rec, 'e2eeRequired', false)
    );
  }

  private static readRecordMeetingTitle(target: Object | null, fallbackTitle: string): string {
    const propTitle: string = fallbackTitle.trim();
    if (propTitle.length > 0) {
      return propTitle;
    }
    if (target === null) {
      return '';
    }
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(target);
    return rec !== null ? JsonFieldReader.str(rec, 'meetingTitle').trim() : '';
  }

  private static isRecordMeetingInvite(target: Object | null, fallbackFlag: boolean): boolean {
    if (fallbackFlag) {
      return true;
    }
    if (target === null) {
      return false;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(target);
    if (rec === null) {
      return false;
    }
    return (
      JsonFieldReader.bool(rec, 'isMeetingInvite', false) ||
      JsonFieldReader.str(rec, 'mode').trim().toLowerCase() === 'meeting_invite'
    );
  }

  private isSessionE2eeEnabled(): boolean {
    return (
      this.e2eeEnabled ||
      (this.callSession !== null && this.callSession.e2eeRequired) ||
      CallOverlay.hasRecordE2ee(this.callSession)
    );
  }

  private resolveSessionMeetingTitle(): string {
    return CallOverlay.readRecordMeetingTitle(this.callSession, this.meetingTitle);
  }

  private isSessionMeetingInvite(): boolean {
    return CallOverlay.isRecordMeetingInvite(this.callSession, this.isMeetingInvite);
  }

  private isBannerE2eeEnabled(): boolean {
    return this.e2eeEnabled || CallOverlay.hasRecordE2ee(this.incomingBanner);
  }

  private resolveBannerMeetingTitle(): string {
    return CallOverlay.readRecordMeetingTitle(this.incomingBanner, this.meetingTitle);
  }

  private isBannerMeetingInvite(): boolean {
    return CallOverlay.isRecordMeetingInvite(this.incomingBanner, this.isMeetingInvite);
  }

  private resolveBannerSubtitle(banner: IncomingCallBannerState): string {
    if (this.isBannerMeetingInvite()) {
      return AppStrings.currentLanguageCode() === 'en' ? 'Meeting Invitation' : '邀请你加入会议';
    }
    return EntryStrings.incomingCallTitle(banner.callType === CallType.VIDEO);
  }

  private meetingInviteBadgeLabel(): string {
    return AppStrings.currentLanguageCode() === 'en' ? 'Meeting Invite' : '会议邀请';
  }

  private shouldShowFullCallStage(): boolean {
    return this.callSession !== null &&
      this.callSession.phase !== CallPhase.IDLE &&
      this.callSession.phase !== CallPhase.ENDED &&
      !this.callSession.isIncoming;
  }

  private shouldShowIncomingBanner(): boolean {
    if (this.incomingBanner === null || !this.incomingBanner.visible) {
      return false;
    }
    return this.callSession === null ||
      this.callSession.phase === CallPhase.IDLE ||
      this.callSession.phase === CallPhase.INCOMING_RINGING ||
      this.callSession.phase === CallPhase.ENDED;
  }

  private isConnectedIncomingCall(): boolean {
    return this.callSession !== null &&
      this.callSession.isIncoming &&
      (this.callSession.phase === CallPhase.CONNECTING ||
        this.callSession.phase === CallPhase.CONNECTED);
  }

  build() {
    if (this.shouldShowFullCallStage() || this.isConnectedIncomingCall()) {
      // Full-screen 1v1 Audio / Video Call Stage
      Stack({ alignContent: Alignment.Bottom }) {
        Column() {
          if (
            this.callSession !== null &&
            this.callSession.callType === CallType.VIDEO &&
            this.callSession.phase === CallPhase.CONNECTED &&
            this.callRoomHandle > 0
          ) {
            Stack({ alignContent: Alignment.Top }) {
              NativeVideoXComponent({
                roomHandle: this.callRoomHandle,
                participantIdentity: this.callSession.peerUserId,
                trackSid: '',
                trackSource: KernelTrackSource.CAMERA,
                surfaceComponentId: `cohavora_call_remote_${this.callSession.callId}`,
                mirrorHorizontal: false,
                placeholderColor: '#FF0B111A'
              })
              .width('100%')
              .height('100%')

              if (this.isSessionE2eeEnabled() || this.resolveSessionMeetingTitle().length > 0) {
                Row({ space: 8 }) {
                  if (this.resolveSessionMeetingTitle().length > 0) {
                    StatusBadgePill({
                      text: this.resolveSessionMeetingTitle(),
                      tone: StatusBadgeTone.ACCENT
                    })
                  }
                  if (this.isSessionE2eeEnabled()) {
                    StatusBadgePill({
                      text: 'E2EE',
                      tone: StatusBadgeTone.SUCCESS
                    })
                  }
                }
                .padding({
                  left: 16,
                  right: 16,
                  top: Math.max(12, this.topAvoidInsetVp + 8)
                })
                .hitTestBehavior(HitTestMode.None)
              }
            }
            .width('100%')
            .height('100%')
          } else {
            Column({ space: 14 }) {
              Stack({ alignContent: Alignment.Center }) {
                if (
                  this.callSession !== null &&
                  (this.callSession.phase === CallPhase.OUTGOING_RINGING ||
                    this.callSession.phase === CallPhase.CONNECTING)
                ) {
                  CallAvatarPulseRings()
                }
                AvatarCircle({
                  displayName: this.callSession !== null ? this.callSession.peerNickname : 'Cohavora',
                  imageUrl: this.callSession !== null ? this.callSession.peerFaceUrl : '',
                  sizeVp: 92,
                  highlighted: this.callSession !== null && this.callSession.phase === CallPhase.CONNECTED
                })
              }
              .width(156)
              .height(156)

              Text(this.callSession !== null ? this.callSession.peerNickname : '')
                .fontSize(24)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')

              if (this.resolveSessionMeetingTitle().length > 0) {
                Text(this.resolveSessionMeetingTitle())
                  .fontSize(14)
                  .fontWeight(FontWeight.Medium)
                  .fontColor('#FF2DD4BF')
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                  .padding({ left: 24, right: 24 })
              }

              Row({ space: 8 }) {
                if (this.isSessionMeetingInvite()) {
                  StatusBadgePill({
                    text: this.meetingInviteBadgeLabel(),
                    tone: StatusBadgeTone.ACCENT
                  })
                }

                StatusBadgePill({
                  text: this.callSession !== null && this.callSession.phase === CallPhase.CONNECTED
                    ? EntryStrings.callConnected()
                    : (this.callSession !== null && this.callSession.phase === CallPhase.CONNECTING
                      ? EntryStrings.callConnecting()
                      : EntryStrings.outgoingCallStatus(
                        this.callSession !== null && this.callSession.callType === CallType.VIDEO
                      )),
                  tone: this.callSession !== null && this.callSession.phase === CallPhase.CONNECTED
                    ? StatusBadgeTone.SUCCESS
                    : StatusBadgeTone.ACCENT
                })

                if (this.isSessionE2eeEnabled()) {
                  StatusBadgePill({
                    text: 'E2EE',
                    tone: StatusBadgeTone.SUCCESS
                  })
                }
              }
            }
            .width('100%')
            .height('100%')
            .justifyContent(FlexAlign.Center)
          }
        }
        .width('100%')
        .height('100%')
        .backgroundColor('#FF0A0F18')

        // Bottom 1v1 Call Controls
        Row({ space: 12 }) {
          Button(EntryStrings.callMic())
            .height(44)
            .layoutWeight(1)
            .fontSize(13)
            .fontColor(this.callMicOn ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.callMicOn ? '#FF2DD4BF' : '#33FFFFFF')
            .borderRadius(16)
            .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
            .onClick(() => {
              this.onToggleCallMic();
            })

          Button(EntryStrings.callSpeaker())
            .height(44)
            .layoutWeight(1)
            .fontSize(13)
            .fontColor(this.callSpeakerOn ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.callSpeakerOn ? '#FF2DD4BF' : '#33FFFFFF')
            .borderRadius(16)
            .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
            .onClick(() => {
              this.onToggleCallSpeaker();
            })

          if (this.callSession !== null && this.callSession.callType === CallType.VIDEO) {
            Button(EntryStrings.callCamera())
              .height(44)
              .layoutWeight(1)
              .fontSize(13)
              .fontColor(this.callCamOn ? '#FF0B111A' : '#FFFFFFFF')
              .backgroundColor(this.callCamOn ? '#FF2DD4BF' : '#33FFFFFF')
              .borderRadius(16)
              .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
              .onClick(() => {
                this.onToggleCallCamera();
              })
          }

          Button(
            this.callSession !== null && this.callSession.phase === CallPhase.OUTGOING_RINGING
              ? EntryStrings.cancelCall()
              : EntryStrings.hangup()
          )
            .height(44)
            .layoutWeight(1)
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#FFEF4444')
            .borderRadius(16)
            .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
            .onClick(() => {
              this.triggerTouchHaptic();
              this.onHangupCall();
            })
        }
        .width('100%')
        .constraintSize({ maxWidth: 480 })
        .padding({ left: 16, right: 16, top: 12, bottom: 28 })
      }
      .width('100%')
      .height('100%')
      .transition(TransitionEffect.OPACITY.animation({ duration: 180, curve: Curve.FastOutSlowIn }))
    } else if (this.shouldShowIncomingBanner() && !this.suppressedByShareProtection && this.incomingBanner !== null) {
      // Floating Glass Incoming Call Banner at top of screen (full-screen wrapper passes touches through)
      Column() {
        Row({ space: 12 }) {
          AvatarCircle({
            displayName: this.incomingBanner.callerName,
            imageUrl: this.incomingBanner.callerFaceUrl,
            sizeVp: 44,
            highlighted: true
          })

          Column({ space: 3 }) {
            Row({ space: 6 }) {
              Text(this.incomingBanner.callerName)
                .fontSize(15)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)
              if (this.isBannerE2eeEnabled()) {
                StatusBadgePill({
                  text: 'E2EE',
                  tone: StatusBadgeTone.SUCCESS
                })
              }
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Text(this.resolveBannerSubtitle(this.incomingBanner))
              .fontSize(12)
              .fontColor('#FF94A3B8')
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            if (this.resolveBannerMeetingTitle().length > 0) {
              Text(this.resolveBannerMeetingTitle())
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor('#FF2DD4BF')
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
            }
          }
          .alignItems(HorizontalAlign.Start)
          .layoutWeight(1)

          Button(EntryStrings.decline())
            .height(34)
            .fontSize(12)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#FFEF4444')
            .borderRadius(999)
            .padding({ left: 12, right: 12 })
            .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
            .onClick(() => {
              this.triggerTouchHaptic();
              if (this.incomingBanner !== null) {
                this.onDeclineIncoming(this.incomingBanner.callId);
              }
            })

          Button(EntryStrings.accept())
            .height(34)
            .fontSize(12)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FF0B111A')
            .backgroundColor('#FF2DD4BF')
            .borderRadius(999)
            .padding({ left: 12, right: 12 })
            .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
            .onClick(() => {
              this.triggerTouchHaptic();
              if (this.incomingBanner !== null) {
                this.onAcceptIncoming(this.incomingBanner.callId);
              }
            })
        }
        .id('cohavora_call_banner')
        .hitTestBehavior(HitTestMode.Default)
        .width('100%')
        .constraintSize({ maxWidth: 500 })
        .padding({ left: 14, right: 14, top: 12, bottom: 12 })
        .borderRadius(20)
        .backgroundColor('#F0131C2A')
        .border({ width: 1, color: '#442DD4BF' })
        .shadow({ radius: 18, color: '#66000000', offsetX: 0, offsetY: 6 })
      }
      .width('100%')
      .height('100%')
      .alignItems(HorizontalAlign.Center)
      .justifyContent(FlexAlign.Start)
      .padding({
        left: 14,
        right: 14,
        top: Math.max(12, this.topAvoidInsetVp + 8)
      })
      .hitTestBehavior(HitTestMode.None)
      .transition(
        TransitionEffect.OPACITY
          .combine(TransitionEffect.translate({ y: -48 }))
          .animation({ curve: curves.springMotion(0.30, 0.85) })
      )
    } else {
      Column()
        .width(0)
        .height(0)
        .hitTestBehavior(HitTestMode.None)
    }
  }
}
