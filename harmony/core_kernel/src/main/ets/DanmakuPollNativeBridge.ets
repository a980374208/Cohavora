// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CohavoraOhosNapiModule,
  RawNapiDanmakuCallbacks,
  RawNapiDanmakuConfig,
  RawNapiDanmakuLaunchedItem,
  RawNapiDanmakuSendInput,
  RawNapiDanmakuSendResult,
  RawNapiDanmakuViewport,
  RawNapiPollCallbacks,
  RawNapiPollConfig,
  RawNapiPollExportResult
} from 'libcohavora_ohos_napi.so';
import { KernelNativeBridge } from './KernelNativeBridge';

export const DANMAKU_STYLE_SCROLL: number = 0;
export const DANMAKU_STYLE_TOP_PINNED: number = 1;
export const DANMAKU_SIZE_NORMAL: number = 0;
export const DANMAKU_SIZE_LARGE: number = 1;

export const POLL_EXPORT_JSON: number = 0;
export const POLL_EXPORT_CSV: number = 1;

export const POLL_ACTION_CLOSE: number = 0;
export const POLL_ACTION_PUBLISH: number = 1;
export const POLL_ACTION_UNPUBLISH: number = 2;
export const POLL_ACTION_CANCEL: number = 3;
export const POLL_ACTION_ARCHIVE: number = 4;

export interface NativeDanmakuConfig {
  localIsHost: boolean;
  localIsCohost: boolean;
  localVisible: boolean;
  localIdentity: string;
  localDisplayName?: string;
  hostIdentity?: string;
}

export interface NativeDanmakuViewport {
  widthPx: number;
  heightPx: number;
  trackCount: number;
  safeTopInsetPx: number;
  durationMs: number;
}

export interface NativeDanmakuSendInput {
  style: number;
  colorIndex: number;
  sizeTier: number;
  text: string;
}

export interface NativeDanmakuSendResult {
  status: number;
  retryAfterMs: number;
}

export interface NativeDanmakuLaunchedItem {
  trackIndex: number;
  startTimeMs: number;
  durationMs: number;
  speedPxPerSec: number;
  estimatedWidthPx: number;
  colorIndex: number;
  sizeTier: number;
  style: number;
  isLocal: boolean;
  id: string;
  senderIdentity: string;
  senderName: string;
  text: string;
}

export interface NativeDanmakuCallbacks {
  onItemLaunched?: (item: NativeDanmakuLaunchedItem) => void;
  onPolicyChanged?: (enabled: boolean, hostOnly: boolean, epoch: number, revision: number) => void;
}

export interface NativePollConfig {
  localIsHost: boolean;
  localIsCohost: boolean;
  roomSid?: string;
  localIdentity: string;
  hostIdentity?: string;
}

export interface NativePollCallbacks {
  onStateJson?: (stateJson: string, revision: number) => void;
  onAuthorityChanged?: (hostIdentity: string, localIsAuthority: boolean) => void;
}

export interface NativePollExportResult {
  status: number;
  content: string;
}

/**
 * Fail-fast ArkTS -> NAPI bridge for src/kernel_c/cohavora_danmaku_poll_c.h.
 */
export class DanmakuPollNativeBridge {
  private static mod(op: string): CohavoraOhosNapiModule {
    return KernelNativeBridge.requireNativeModule(op);
  }

  private static resolveRoom(op: string, roomHandle: number): Object {
    return KernelNativeBridge.resolveExternalHandle(op, roomHandle);
  }

  public static danmakuConfigure(
    roomHandle: number,
    config: NativeDanmakuConfig,
    callbacks?: NativeDanmakuCallbacks
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuConfigure');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuConfigure', roomHandle);
    const rawCfg: RawNapiDanmakuConfig = {
      localIsHost: config.localIsHost,
      localIsCohost: config.localIsCohost,
      localVisible: config.localVisible,
      localIdentity: config.localIdentity,
      localDisplayName: config.localDisplayName,
      hostIdentity: config.hostIdentity
    };
    const rawCbs: RawNapiDanmakuCallbacks | undefined = callbacks === undefined ? undefined : {
      onItemLaunched: callbacks.onItemLaunched === undefined ? undefined :
        (item: RawNapiDanmakuLaunchedItem): void => {
          if (callbacks.onItemLaunched !== undefined) {
            callbacks.onItemLaunched({
              trackIndex: item.trackIndex,
              startTimeMs: item.startTimeMs,
              durationMs: item.durationMs,
              speedPxPerSec: item.speedPxPerSec,
              estimatedWidthPx: item.estimatedWidthPx,
              colorIndex: item.colorIndex,
              sizeTier: item.sizeTier,
              style: item.style,
              isLocal: item.isLocal,
              id: item.id,
              senderIdentity: item.senderIdentity,
              senderName: item.senderName,
              text: item.text
            });
          }
        },
      onPolicyChanged: callbacks.onPolicyChanged
    };
    return mod.roomDanmakuConfigure(roomObj, rawCfg, rawCbs);
  }

  public static danmakuUpdateViewport(
    roomHandle: number,
    viewport: NativeDanmakuViewport
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuUpdateViewport');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuUpdateViewport', roomHandle);
    const rawVp: RawNapiDanmakuViewport = {
      widthPx: viewport.widthPx,
      heightPx: viewport.heightPx,
      trackCount: viewport.trackCount,
      safeTopInsetPx: viewport.safeTopInsetPx,
      durationMs: viewport.durationMs
    };
    return mod.roomDanmakuUpdateViewport(roomObj, rawVp);
  }

  public static danmakuSend(
    roomHandle: number,
    input: NativeDanmakuSendInput
  ): NativeDanmakuSendResult {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuSend');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuSend', roomHandle);
    const rawIn: RawNapiDanmakuSendInput = {
      style: input.style,
      colorIndex: input.colorIndex,
      sizeTier: input.sizeTier,
      text: input.text
    };
    const res: RawNapiDanmakuSendResult = mod.roomDanmakuSend(roomObj, rawIn);
    return {
      status: res.status,
      retryAfterMs: res.retryAfterMs
    };
  }

  public static danmakuSetPolicy(
    roomHandle: number,
    enabled: boolean,
    hostOnly: boolean
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuSetPolicy');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuSetPolicy', roomHandle);
    return mod.roomDanmakuSetPolicy(roomObj, enabled, hostOnly);
  }

  public static danmakuSetLocalVisible(roomHandle: number, visible: boolean): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuSetLocalVisible');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuSetLocalVisible', roomHandle);
    return mod.roomDanmakuSetLocalVisible(roomObj, visible);
  }

  public static danmakuOnLocalPublicChat(
    roomHandle: number,
    messageId: string,
    text: string
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuOnLocalChat');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuOnLocalChat', roomHandle);
    return mod.roomDanmakuOnLocalChat(roomObj, messageId, text);
  }

  public static danmakuSetAuthority(
    roomHandle: number,
    hostIdentity: string,
    localIsCohost: boolean
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuSetAuthority');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuSetAuthority', roomHandle);
    return mod.roomDanmakuSetAuthority(roomObj, hostIdentity, localIsCohost);
  }

  public static danmakuRetire(roomHandle: number): void {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomDanmakuRetire');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomDanmakuRetire', roomHandle);
    mod.roomDanmakuRetire(roomObj);
  }

  public static pollConfigure(
    roomHandle: number,
    config: NativePollConfig,
    callbacks?: NativePollCallbacks
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollConfigure');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollConfigure', roomHandle);
    const rawCfg: RawNapiPollConfig = {
      localIsHost: config.localIsHost,
      localIsCohost: config.localIsCohost,
      roomSid: config.roomSid,
      localIdentity: config.localIdentity,
      hostIdentity: config.hostIdentity
    };
    const rawCbs: RawNapiPollCallbacks | undefined = callbacks === undefined ? undefined : {
      onStateJson: callbacks.onStateJson,
      onAuthorityChanged: callbacks.onAuthorityChanged
    };
    return mod.roomPollConfigure(roomObj, rawCfg, rawCbs);
  }

  public static pollSetAuthority(
    roomHandle: number,
    hostIdentity: string,
    localIsCohost: boolean
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollSetAuthority');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollSetAuthority', roomHandle);
    return mod.roomPollSetAuthority(roomObj, hostIdentity, localIsCohost);
  }

  public static pollCreateAsync(
    roomHandle: number,
    createJson: string,
    onDone: (status: number, pollId: string, safeDetail: string) => void
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollCreateAsync');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollCreateAsync', roomHandle);
    return mod.roomPollCreateAsync(roomObj, createJson, onDone);
  }

  public static pollCastVoteAsync(
    roomHandle: number,
    pollId: string,
    optionIndices: Array<number>,
    onDone: (status: number, pollId: string, safeDetail: string) => void
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollCastVoteAsync');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollCastVoteAsync', roomHandle);
    return mod.roomPollCastVoteAsync(roomObj, pollId, optionIndices, onDone);
  }

  public static pollManageAsync(
    roomHandle: number,
    pollId: string,
    actionKind: number,
    onDone: (status: number, pollId: string, safeDetail: string) => void
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollManageAsync');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollManageAsync', roomHandle);
    return mod.roomPollManageAsync(roomObj, pollId, actionKind, onDone);
  }

  public static pollRequestDetailAsync(
    roomHandle: number,
    pollId: string,
    offset: number,
    onDone: (status: number, pollId: string, detailJson: string, safeDetail: string) => void
  ): number {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollRequestDetailAsync');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollRequestDetailAsync', roomHandle);
    return mod.roomPollRequestDetailAsync(roomObj, pollId, onDone, offset);
  }

  public static pollExportSnapshot(
    roomHandle: number,
    pollId: string,
    format: number
  ): NativePollExportResult {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollExportSnapshot');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollExportSnapshot', roomHandle);
    const res: RawNapiPollExportResult = mod.roomPollExportSnapshot(roomObj, pollId, format);
    return {
      status: res.status,
      content: res.content
    };
  }

  public static pollRetire(roomHandle: number): void {
    const mod: CohavoraOhosNapiModule = DanmakuPollNativeBridge.mod('roomPollRetire');
    const roomObj: Object = DanmakuPollNativeBridge.resolveRoom('roomPollRetire', roomHandle);
    mod.roomPollRetire(roomObj);
  }
}
