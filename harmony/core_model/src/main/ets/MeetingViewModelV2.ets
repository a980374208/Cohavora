// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { UIUtils } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';
import {
  MeetingUiState,
  ParticipantRole,
  ParticipantUiState,
  TileQuality
} from './MeetingState';

@ObservedV2
export class ParticipantTileVm {
  @Trace public identity: string = '';
  @Trace public displayName: string = '';
  @Trace public faceUrl: string = '';
  @Trace public role: ParticipantRole = ParticipantRole.ATTENDEE;
  @Trace public isLocal: boolean = false;
  @Trace public isSpeaking: boolean = false;
  @Trace public audioLevel: number = 0;
  @Trace public micMuted: boolean = true;
  @Trace public cameraEnabled: boolean = false;
  @Trace public cameraTrackSid: string = '';
  @Trace public screenShareEnabled: boolean = false;
  @Trace public screenShareTrackSid: string = '';
  @Trace public handRaised: boolean = false;
  @Trace public quality: TileQuality = TileQuality.GOOD;
  @Trace public isSip: boolean = false;
  public joinedAtMs: number = 0;

  constructor(src?: ParticipantUiState) {
    if (src !== undefined) {
      this.updateFrom(src);
    }
  }

  public updateFrom(src: ParticipantUiState): void {
    if (this.identity !== src.identity) this.identity = src.identity;
    if (this.displayName !== src.displayName) this.displayName = src.displayName;
    if (this.faceUrl !== src.faceUrl) this.faceUrl = src.faceUrl;
    if (this.role !== src.role) this.role = src.role;
    if (this.isLocal !== src.isLocal) this.isLocal = src.isLocal;
    if (this.isSpeaking !== src.isSpeaking) this.isSpeaking = src.isSpeaking;
    if (Math.abs(this.audioLevel - src.audioLevel) >= 0.005) this.audioLevel = src.audioLevel;
    if (this.micMuted !== src.micMuted) this.micMuted = src.micMuted;
    if (this.cameraEnabled !== src.cameraEnabled) this.cameraEnabled = src.cameraEnabled;
    if (this.cameraTrackSid !== src.cameraTrackSid) this.cameraTrackSid = src.cameraTrackSid;
    if (this.screenShareEnabled !== src.screenShareEnabled) this.screenShareEnabled = src.screenShareEnabled;
    if (this.screenShareTrackSid !== src.screenShareTrackSid) this.screenShareTrackSid = src.screenShareTrackSid;
    if (this.handRaised !== src.handRaised) this.handRaised = src.handRaised;
    if (this.quality !== src.quality) this.quality = src.quality;
    const nextIsSip: boolean = src.isSip === true;
    if (this.isSip !== nextIsSip) this.isSip = nextIsSip;
    this.joinedAtMs = src.joinedAtMs;
  }

  public toSnapshot(): ParticipantUiState {
    return {
      identity: this.identity,
      displayName: this.displayName,
      faceUrl: this.faceUrl,
      role: this.role,
      isLocal: this.isLocal,
      isSpeaking: this.isSpeaking,
      audioLevel: this.audioLevel,
      micMuted: this.micMuted,
      cameraEnabled: this.cameraEnabled,
      cameraTrackSid: this.cameraTrackSid,
      screenShareEnabled: this.screenShareEnabled,
      screenShareTrackSid: this.screenShareTrackSid,
      handRaised: this.handRaised,
      quality: this.quality,
      joinedAtMs: this.joinedAtMs,
      isSip: this.isSip
    };
  }
}

@ObservedV2
export class MeetingRoomStoreV2 {
  @Trace public roomHandle: number = 0;
  @Trace public connected: boolean = false;
  @Trace public reconnecting: boolean = false;
  @Trace public reconnectAttempt: number = 0;
  @Trace public e2eeEnabled: boolean = false;
  @Trace public localIdentity: string = '';
  @Trace public pinnedParticipantId: string = '';
  @Trace public spotlightParticipantId: string = '';
  @Trace public activeShareParticipantId: string = '';
  @Trace public activeShareTrackSid: string = '';
  @Trace public micEnabled: boolean = false;
  @Trace public cameraEnabled: boolean = false;
  @Trace public screenShareEnabled: boolean = false;
  @Trace public speakerEnabled: boolean = true;
  @Trace public participants: Array<ParticipantTileVm> = [];

  private readonly tileById: Map<string, ParticipantTileVm> = new Map<string, ParticipantTileVm>();

  public findTile(identity: string): ParticipantTileVm | null {
    const found: ParticipantTileVm | undefined = this.tileById.get(identity);
    return found !== undefined ? found : null;
  }

  public updateParticipantAudioLevel(identity: string, audioLevel: number, isSpeaking: boolean): void {
    const vm: ParticipantTileVm | undefined = this.tileById.get(identity);
    if (vm === undefined) {
      return;
    }
    if (Math.abs(vm.audioLevel - audioLevel) >= 0.005) {
      vm.audioLevel = audioLevel;
    }
    if (vm.isSpeaking !== isSpeaking) {
      vm.isSpeaking = isSpeaking;
    }
  }

  public clear(): void {
    this.tileById.clear();
    this.participants = [];
    this.roomHandle = 0;
    this.connected = false;
  }

  public syncFromEngineState(next: MeetingUiState, roomHandle: number): void {
    const applyBatch = (): void => {
      if (this.roomHandle !== roomHandle) this.roomHandle = roomHandle;
      if (this.connected !== next.connected) this.connected = next.connected;
      if (this.reconnecting !== next.reconnecting) this.reconnecting = next.reconnecting;
      if (this.reconnectAttempt !== next.reconnectAttempt) this.reconnectAttempt = next.reconnectAttempt;
      if (this.e2eeEnabled !== next.e2eeEnabled) this.e2eeEnabled = next.e2eeEnabled;
      if (this.localIdentity !== next.localIdentity) this.localIdentity = next.localIdentity;
      if (this.pinnedParticipantId !== next.pinnedParticipantId) this.pinnedParticipantId = next.pinnedParticipantId;
      if (this.spotlightParticipantId !== next.spotlightParticipantId) this.spotlightParticipantId = next.spotlightParticipantId;
      if (this.activeShareParticipantId !== next.activeShareParticipantId) {
        this.activeShareParticipantId = next.activeShareParticipantId;
      }
      if (this.activeShareTrackSid !== next.activeShareTrackSid) this.activeShareTrackSid = next.activeShareTrackSid;
      if (this.micEnabled !== next.micEnabled) this.micEnabled = next.micEnabled;
      if (this.cameraEnabled !== next.cameraEnabled) this.cameraEnabled = next.cameraEnabled;
      if (this.screenShareEnabled !== next.screenShareEnabled) this.screenShareEnabled = next.screenShareEnabled;
      if (this.speakerEnabled !== next.speakerEnabled) this.speakerEnabled = next.speakerEnabled;

      const nextOrdered: Array<ParticipantTileVm> = [];
      const seenIds: Set<string> = new Set<string>();
      for (let i: number = 0; i < next.participants.length; i++) {
        const raw: ParticipantUiState = next.participants[i];
        seenIds.add(raw.identity);
        let vm: ParticipantTileVm | undefined = this.tileById.get(raw.identity);
        if (vm === undefined) {
          vm = new ParticipantTileVm(raw);
          this.tileById.set(raw.identity, vm);
        } else {
          vm.updateFrom(raw);
        }
        nextOrdered.push(vm);
      }

      const staleIds: Array<string> = [];
      this.tileById.forEach((_v: ParticipantTileVm, key: string) => {
        if (!seenIds.has(key)) {
          staleIds.push(key);
        }
      });
      for (let i: number = 0; i < staleIds.length; i++) {
        this.tileById.delete(staleIds[i]);
      }

      let orderChanged: boolean = nextOrdered.length !== this.participants.length;
      if (!orderChanged) {
        for (let i: number = 0; i < nextOrdered.length; i++) {
          if (this.participants[i].identity !== nextOrdered[i].identity) {
            orderChanged = true;
            break;
          }
        }
      }
      if (orderChanged) {
        this.participants = nextOrdered;
      }
    };

    if (deviceInfo.sdkApiVersion >= 22) {
      try {
        UIUtils.applySync(applyBatch);
        return;
      } catch (_) {
      }
    }
    applyBatch();
  }
}

export function buildRepeatVirtualScrollOptions(
  totalCount: number,
  reusable: boolean = true
): VirtualScrollOptions {
  if (deviceInfo.sdkApiVersion >= 26) {
    return {
      totalCount: totalCount,
      reusable: reusable,
      memoryOptimizationStrategy: RepeatMemOptStrategy.ENABLE_AUTO_CACHE_OPTIMIZATION
    };
  }
  return {
    totalCount: totalCount,
    reusable: reusable
  };
}
