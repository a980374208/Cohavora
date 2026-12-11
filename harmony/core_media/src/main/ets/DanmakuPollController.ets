// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CohavoraLogger,
  DANMAKU_SIZE_NORMAL,
  DANMAKU_STYLE_SCROLL,
  DanmakuPollNativeBridge,
  NativeDanmakuConfig,
  NativeDanmakuLaunchedItem,
  NativeDanmakuSendInput,
  NativeDanmakuSendResult,
  NativeDanmakuViewport,
  NativePollConfig,
  NativePollExportResult,
  POLL_EXPORT_CSV,
  POLL_EXPORT_JSON
} from 'core_kernel';
import { JsonFieldReader } from 'core_network';

const DP_LOG_TAG: string = 'DanmakuPollController';

export const KERNEL_STATUS_OK: number = 0;
export const KERNEL_STATUS_INVALID_ARGUMENT: number = 1;
export const KERNEL_STATUS_INVALID_STATE: number = 2;
export const KERNEL_STATUS_TIMEOUT: number = 12;
export const KERNEL_STATUS_QUEUE_FULL: number = 14;
export const KERNEL_STATUS_NOT_FOUND: number = 15;
export const KERNEL_STATUS_RPC_ERROR: number = 16;

export const POLL_STATUS_OPEN: number = 0;
export const POLL_STATUS_CLOSED: number = 1;
export const POLL_STATUS_PUBLISHED: number = 2;
export const POLL_STATUS_CANCELLED: number = 3;
export const POLL_STATUS_ARCHIVED: number = 4;

export const POLL_CHOICE_SINGLE: number = 0;
export const POLL_CHOICE_MULTIPLE: number = 1;

export const POLL_VISIBILITY_LIVE_PUBLIC: number = 0;
export const POLL_VISIBILITY_AFTER_VOTE: number = 1;
export const POLL_VISIBILITY_HOST_ONLY_UNTIL_PUBLISHED: number = 2;

const MAX_ACTIVE_DANMAKU_ITEMS: number = 64;
const COOLDOWN_HOST_MS: number = 300;
const COOLDOWN_MEMBER_MS: number = 1000;

export interface DanmakuActiveItem {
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

export interface DanmakuPolicySnapshot {
  enabled: boolean;
  hostOnly: boolean;
  localVisible: boolean;
  epoch: number;
  revision: number;
  localIsAuthority: boolean;
}

export interface DanmakuSendOutcome {
  ok: boolean;
  status: number;
  retryAfterMs: number;
  reasonCode: string;
}

export interface PollOptionSnapshot {
  index: number;
  text: string;
  count: number;
  percentage: number;
  voters: Array<string>;
}

export interface PollViewSnapshot {
  pollId: string;
  revision: number;
  title: string;
  status: string;
  statusCode: number;
  choiceMode: number;
  minChoices: number;
  maxChoices: number;
  anonymous: boolean;
  allowChangeVote: boolean;
  visibility: number;
  publishOnClose: boolean;
  createdAtMs: number;
  deadlineMs: number;
  creatorIdentity: string;
  totalVoters: number;
  totalVotes: number;
  countsVisible: boolean;
  hasVoted: boolean;
  myOptions: Array<number>;
  options: Array<PollOptionSnapshot>;
}

export interface PollRoomSnapshot {
  version: number;
  epoch: number;
  roomRev: number;
  localIsHost: boolean;
  localIsAuthority: boolean;
  hostIdentity: string;
  polls: Array<PollViewSnapshot>;
  activeUnvotedCount: number;
}

export interface PollCreateFormInput {
  title: string;
  options: Array<string>;
  choiceMode: number;
  minChoices: number;
  maxChoices: number;
  anonymous: boolean;
  allowChangeVote: boolean;
  visibility: number;
  durationSec: number;
  publishOnClose: boolean;
}

export interface PollActionOutcome {
  ok: boolean;
  status: number;
  pollId: string;
  safeDetail: string;
}

export interface PollDetailSnapshot {
  ok: boolean;
  status: number;
  pollId: string;
  nextOffset: number;
  totalVoters: number;
  hasMore: boolean;
  optionVoters: Array<Array<string>>;
  safeDetail: string;
}

export interface DanmakuPollControllerListener {
  onDanmakuItemsChanged?: (items: Array<DanmakuActiveItem>) => void;
  onDanmakuPolicyChanged?: (policy: DanmakuPolicySnapshot) => void;
  onDanmakuCooldownChanged?: (remainingMs: number) => void;
  onPollStateChanged?: (snapshot: PollRoomSnapshot) => void;
}

function createDefaultDanmakuPolicy(): DanmakuPolicySnapshot {
  return {
    enabled: true,
    hostOnly: false,
    localVisible: true,
    epoch: 0,
    revision: 0,
    localIsAuthority: false
  };
}

function createEmptyPollRoomSnapshot(): PollRoomSnapshot {
  return {
    version: 1,
    epoch: 0,
    roomRev: 0,
    localIsHost: false,
    localIsAuthority: false,
    hostIdentity: '',
    polls: [],
    activeUnvotedCount: 0
  };
}

function copyDanmakuPolicy(src: DanmakuPolicySnapshot): DanmakuPolicySnapshot {
  return {
    enabled: src.enabled,
    hostOnly: src.hostOnly,
    localVisible: src.localVisible,
    epoch: src.epoch,
    revision: src.revision,
    localIsAuthority: src.localIsAuthority
  };
}

function copyPollOption(src: PollOptionSnapshot): PollOptionSnapshot {
  return {
    index: src.index,
    text: src.text,
    count: src.count,
    percentage: src.percentage,
    voters: src.voters.slice()
  };
}

function copyPollView(src: PollViewSnapshot): PollViewSnapshot {
  const copiedOpts: Array<PollOptionSnapshot> = [];
  for (let i: number = 0; i < src.options.length; i++) {
    copiedOpts.push(copyPollOption(src.options[i]));
  }
  return {
    pollId: src.pollId,
    revision: src.revision,
    title: src.title,
    status: src.status,
    statusCode: src.statusCode,
    choiceMode: src.choiceMode,
    minChoices: src.minChoices,
    maxChoices: src.maxChoices,
    anonymous: src.anonymous,
    allowChangeVote: src.allowChangeVote,
    visibility: src.visibility,
    publishOnClose: src.publishOnClose,
    createdAtMs: src.createdAtMs,
    deadlineMs: src.deadlineMs,
    creatorIdentity: src.creatorIdentity,
    totalVoters: src.totalVoters,
    totalVotes: src.totalVotes,
    countsVisible: src.countsVisible,
    hasVoted: src.hasVoted,
    myOptions: src.myOptions.slice(),
    options: copiedOpts
  };
}

function copyPollRoomSnapshot(src: PollRoomSnapshot): PollRoomSnapshot {
  const copiedPolls: Array<PollViewSnapshot> = [];
  for (let i: number = 0; i < src.polls.length; i++) {
    copiedPolls.push(copyPollView(src.polls[i]));
  }
  return {
    version: src.version,
    epoch: src.epoch,
    roomRev: src.roomRev,
    localIsHost: src.localIsHost,
    localIsAuthority: src.localIsAuthority,
    hostIdentity: src.hostIdentity,
    polls: copiedPolls,
    activeUnvotedCount: src.activeUnvotedCount
  };
}

/**
 * Single-source-of-truth HarmonyOS controller driving C++ Danmaku & Poll session engines
 * via DanmakuPollNativeBridge (zero ArkTS protocol/rate-limit/dedup/CSV reimplementation).
 */
export class DanmakuPollController {
  private roomHandle: number = 0;
  private generation: number = 0;
  private configured: boolean = false;
  private localIsHost: boolean = false;
  private localIsCohost: boolean = false;
  private hostIdentity: string = '';

  private activeDanmakuItems: Array<DanmakuActiveItem> = [];
  private danmakuPolicy: DanmakuPolicySnapshot = createDefaultDanmakuPolicy();
  private pollSnapshot: PollRoomSnapshot = createEmptyPollRoomSnapshot();

  private cooldownUntilMs: number = 0;
  private cooldownTimerId: number = -1;
  private listeners: Array<DanmakuPollControllerListener> = [];

  public addListener(listener: DanmakuPollControllerListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public removeListener(listener: DanmakuPollControllerListener): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public isConfigured(): boolean {
    return this.configured && this.roomHandle > 0;
  }

  public getActiveDanmakuItems(): Array<DanmakuActiveItem> {
    this.pruneExpiredItemsInternal(Date.now(), false);
    return this.activeDanmakuItems.slice();
  }

  public getDanmakuPolicy(): DanmakuPolicySnapshot {
    return copyDanmakuPolicy(this.danmakuPolicy);
  }

  public getPollSnapshot(): PollRoomSnapshot {
    return copyPollRoomSnapshot(this.pollSnapshot);
  }

  public getCooldownRemainingMs(): number {
    const rem: number = this.cooldownUntilMs - Date.now();
    return rem > 0 ? rem : 0;
  }

  public configure(
    roomHandle: number,
    localIdentity: string,
    localDisplayName: string,
    hostIdentity: string,
    localIsHost: boolean,
    localIsCohost: boolean,
    roomSid: string = '',
    localVisible: boolean = true
  ): boolean {
    if (roomHandle <= 0 || localIdentity.trim().length === 0) {
      return false;
    }

    if (this.configured && this.roomHandle > 0 && this.roomHandle !== roomHandle) {
      this.retire();
    }

    const nextGen: number = ++this.generation;
    this.roomHandle = roomHandle;
    this.localIsHost = localIsHost;
    this.localIsCohost = localIsCohost;
    this.hostIdentity = hostIdentity;
    this.danmakuPolicy = {
      enabled: true,
      hostOnly: false,
      localVisible: localVisible,
      epoch: 0,
      revision: 0,
      localIsAuthority: localIsHost || localIsCohost
    };
    this.pollSnapshot = {
      version: 1,
      epoch: 0,
      roomRev: 0,
      localIsHost: localIsHost,
      localIsAuthority: localIsHost || localIsCohost,
      hostIdentity: hostIdentity,
      polls: [],
      activeUnvotedCount: 0
    };
    this.activeDanmakuItems = [];

    const danmakuCfg: NativeDanmakuConfig = {
      localIsHost: localIsHost,
      localIsCohost: localIsCohost,
      localVisible: localVisible,
      localIdentity: localIdentity,
      localDisplayName: localDisplayName,
      hostIdentity: hostIdentity
    };
    const dmStatus: number = DanmakuPollNativeBridge.danmakuConfigure(roomHandle, danmakuCfg, {
      onItemLaunched: (item: NativeDanmakuLaunchedItem): void => {
        if (this.generation !== nextGen || this.roomHandle !== roomHandle) {
          return;
        }
        this.handleLaunchedItem(item);
      },
      onPolicyChanged: (enabled: boolean, hostOnly: boolean, epoch: number, revision: number): void => {
        if (this.generation !== nextGen || this.roomHandle !== roomHandle) {
          return;
        }
        this.danmakuPolicy = {
          enabled: enabled,
          hostOnly: hostOnly,
          localVisible: this.danmakuPolicy.localVisible,
          epoch: epoch,
          revision: revision,
          localIsAuthority: this.localIsHost || this.localIsCohost
        };
        this.notifyDanmakuPolicyChanged();
      }
    });

    const pollCfg: NativePollConfig = {
      localIsHost: localIsHost,
      localIsCohost: localIsCohost,
      roomSid: roomSid,
      localIdentity: localIdentity,
      hostIdentity: hostIdentity
    };
    const pollStatus: number = DanmakuPollNativeBridge.pollConfigure(roomHandle, pollCfg, {
      onStateJson: (stateJson: string, _revision: number): void => {
        if (this.generation !== nextGen || this.roomHandle !== roomHandle) {
          return;
        }
        this.handlePollStateJson(stateJson);
      },
      onAuthorityChanged: (newHostIdentity: string, localIsAuthority: boolean): void => {
        if (this.generation !== nextGen || this.roomHandle !== roomHandle) {
          return;
        }
        this.hostIdentity = newHostIdentity;
        this.localIsHost = newHostIdentity.length > 0 && newHostIdentity === localIdentity;
        this.pollSnapshot = {
          version: this.pollSnapshot.version,
          epoch: this.pollSnapshot.epoch,
          roomRev: this.pollSnapshot.roomRev,
          localIsHost: this.localIsHost,
          localIsAuthority: localIsAuthority,
          hostIdentity: newHostIdentity,
          polls: this.pollSnapshot.polls,
          activeUnvotedCount: this.pollSnapshot.activeUnvotedCount
        };
        this.danmakuPolicy = {
          enabled: this.danmakuPolicy.enabled,
          hostOnly: this.danmakuPolicy.hostOnly,
          localVisible: this.danmakuPolicy.localVisible,
          epoch: this.danmakuPolicy.epoch,
          revision: this.danmakuPolicy.revision,
          localIsAuthority: localIsAuthority
        };
        this.notifyDanmakuPolicyChanged();
        this.notifyPollStateChanged();
      }
    });

    this.configured = dmStatus === KERNEL_STATUS_OK && pollStatus === KERNEL_STATUS_OK;
    this.notifyDanmakuItemsChanged();
    this.notifyDanmakuPolicyChanged();
    this.notifyPollStateChanged();
    return this.configured;
  }

  public setAuthority(hostIdentity: string, localIsCohost: boolean, localIdentity: string = ''): void {
    if (!this.configured || this.roomHandle <= 0) {
      return;
    }
    this.hostIdentity = hostIdentity;
    this.localIsCohost = localIsCohost;
    if (localIdentity.length > 0) {
      this.localIsHost = hostIdentity.length > 0 && hostIdentity === localIdentity;
    }
    DanmakuPollNativeBridge.danmakuSetAuthority(this.roomHandle, hostIdentity, localIsCohost);
    DanmakuPollNativeBridge.pollSetAuthority(this.roomHandle, hostIdentity, localIsCohost);
  }

  public updateViewport(
    widthPx: number,
    heightPx: number,
    trackCount: number,
    safeTopInsetPx: number = 0,
    durationMs: number = 7500
  ): void {
    if (!this.configured || this.roomHandle <= 0 || widthPx <= 0 || heightPx <= 0) {
      return;
    }
    const vp: NativeDanmakuViewport = {
      widthPx: Math.round(widthPx),
      heightPx: Math.round(heightPx),
      trackCount: Math.max(1, Math.round(trackCount)),
      safeTopInsetPx: Math.max(0, Math.round(safeTopInsetPx)),
      durationMs: Math.max(1500, Math.round(durationMs))
    };
    DanmakuPollNativeBridge.danmakuUpdateViewport(this.roomHandle, vp);
  }

  public sendDanmaku(
    text: string,
    colorIndex: number = 0,
    sizeTier: number = DANMAKU_SIZE_NORMAL,
    style: number = DANMAKU_STYLE_SCROLL
  ): DanmakuSendOutcome {
    if (!this.configured || this.roomHandle <= 0) {
      return {
        ok: false,
        status: KERNEL_STATUS_INVALID_STATE,
        retryAfterMs: 0,
        reasonCode: 'not_configured'
      };
    }
    const input: NativeDanmakuSendInput = {
      style: style,
      colorIndex: colorIndex,
      sizeTier: sizeTier,
      text: text
    };
    const res: NativeDanmakuSendResult = DanmakuPollNativeBridge.danmakuSend(this.roomHandle, input);
    if (res.status === KERNEL_STATUS_OK) {
      const cdMs: number = (this.localIsHost || this.localIsCohost) ? COOLDOWN_HOST_MS : COOLDOWN_MEMBER_MS;
      this.startCooldownTimer(cdMs);
      return {
        ok: true,
        status: res.status,
        retryAfterMs: 0,
        reasonCode: 'ok'
      };
    }
    if (res.status === KERNEL_STATUS_QUEUE_FULL && res.retryAfterMs > 0) {
      this.startCooldownTimer(res.retryAfterMs);
      return {
        ok: false,
        status: res.status,
        retryAfterMs: res.retryAfterMs,
        reasonCode: 'rate_limited'
      };
    }
    if (res.status === KERNEL_STATUS_INVALID_ARGUMENT) {
      return {
        ok: false,
        status: res.status,
        retryAfterMs: 0,
        reasonCode: 'invalid_input'
      };
    }
    return {
      ok: false,
      status: res.status,
      retryAfterMs: res.retryAfterMs,
      reasonCode: !this.danmakuPolicy.enabled
        ? 'policy_disabled'
        : (this.danmakuPolicy.hostOnly && !this.danmakuPolicy.localIsAuthority ? 'host_only' : 'invalid_state')
    };
  }

  public setDanmakuPolicy(enabled: boolean, hostOnly: boolean): boolean {
    if (!this.configured || this.roomHandle <= 0) {
      return false;
    }
    const status: number = DanmakuPollNativeBridge.danmakuSetPolicy(this.roomHandle, enabled, hostOnly);
    return status === KERNEL_STATUS_OK;
  }

  public setDanmakuLocalVisible(visible: boolean): void {
    if (this.danmakuPolicy.localVisible === visible) {
      return;
    }
    this.danmakuPolicy = {
      enabled: this.danmakuPolicy.enabled,
      hostOnly: this.danmakuPolicy.hostOnly,
      localVisible: visible,
      epoch: this.danmakuPolicy.epoch,
      revision: this.danmakuPolicy.revision,
      localIsAuthority: this.danmakuPolicy.localIsAuthority
    };
    if (this.configured && this.roomHandle > 0) {
      DanmakuPollNativeBridge.danmakuSetLocalVisible(this.roomHandle, visible);
    }
    if (!visible && this.activeDanmakuItems.length > 0) {
      this.activeDanmakuItems = [];
      this.notifyDanmakuItemsChanged();
    }
    this.notifyDanmakuPolicyChanged();
  }

  public onLocalPublicChat(messageId: string, text: string): void {
    const cleanText: string = text.trim();
    if (cleanText.length === 0 || !this.configured || this.roomHandle <= 0) {
      return;
    }
    DanmakuPollNativeBridge.danmakuOnLocalPublicChat(this.roomHandle, messageId, cleanText);
  }

  public pruneExpiredItems(nowMs: number = Date.now()): void {
    this.pruneExpiredItemsInternal(nowMs, true);
  }

  public createPollAsync(spec: PollCreateFormInput): Promise<PollActionOutcome> {
    if (!this.configured || this.roomHandle <= 0) {
      const failOutcome: PollActionOutcome = {
        ok: false,
        status: KERNEL_STATUS_INVALID_STATE,
        pollId: '',
        safeDetail: 'not_configured'
      };
      return Promise.resolve<PollActionOutcome>(failOutcome);
    }
    const payload: Record<string, Object> = {
      'title': spec.title,
      'options': spec.options,
      'choice_mode': spec.choiceMode,
      'min_choices': spec.minChoices,
      'max_choices': spec.maxChoices,
      'anonymous': spec.anonymous,
      'allow_change_vote': spec.allowChangeVote,
      'visibility': spec.visibility,
      'duration_sec': spec.durationSec,
      'publish_on_close': spec.publishOnClose
    };
    const createJson: string = JSON.stringify(payload);
    const activeGen: number = this.generation;
    const handle: number = this.roomHandle;
    return new Promise<PollActionOutcome>((resolve) => {
      const dispatchStatus: number = DanmakuPollNativeBridge.pollCreateAsync(
        handle,
        createJson,
        (status: number, pollId: string, safeDetail: string): void => {
          if (this.generation !== activeGen) {
            resolve({ ok: false, status: KERNEL_STATUS_INVALID_STATE, pollId: '', safeDetail: 'retired' });
            return;
          }
          resolve({
            ok: status === KERNEL_STATUS_OK,
            status: status,
            pollId: pollId,
            safeDetail: safeDetail
          });
        }
      );
      if (dispatchStatus !== KERNEL_STATUS_OK) {
        resolve({
          ok: false,
          status: dispatchStatus,
          pollId: '',
          safeDetail: 'dispatch_failed'
        });
      }
    });
  }

  public castVoteAsync(pollId: string, optionIndices: Array<number>): Promise<PollActionOutcome> {
    if (!this.configured || this.roomHandle <= 0 || pollId.length === 0 || optionIndices.length === 0) {
      const failOutcome: PollActionOutcome = {
        ok: false,
        status: KERNEL_STATUS_INVALID_ARGUMENT,
        pollId: pollId,
        safeDetail: 'invalid_argument'
      };
      return Promise.resolve<PollActionOutcome>(failOutcome);
    }
    const activeGen: number = this.generation;
    const handle: number = this.roomHandle;
    return new Promise<PollActionOutcome>((resolve) => {
      const dispatchStatus: number = DanmakuPollNativeBridge.pollCastVoteAsync(
        handle,
        pollId,
        optionIndices,
        (status: number, outPollId: string, safeDetail: string): void => {
          if (this.generation !== activeGen) {
            resolve({ ok: false, status: KERNEL_STATUS_INVALID_STATE, pollId: pollId, safeDetail: 'retired' });
            return;
          }
          resolve({
            ok: status === KERNEL_STATUS_OK,
            status: status,
            pollId: outPollId.length > 0 ? outPollId : pollId,
            safeDetail: safeDetail
          });
        }
      );
      if (dispatchStatus !== KERNEL_STATUS_OK) {
        resolve({
          ok: false,
          status: dispatchStatus,
          pollId: pollId,
          safeDetail: 'dispatch_failed'
        });
      }
    });
  }

  public managePollAsync(pollId: string, actionKind: number): Promise<PollActionOutcome> {
    if (!this.configured || this.roomHandle <= 0 || pollId.length === 0) {
      const failOutcome: PollActionOutcome = {
        ok: false,
        status: KERNEL_STATUS_INVALID_ARGUMENT,
        pollId: pollId,
        safeDetail: 'invalid_argument'
      };
      return Promise.resolve<PollActionOutcome>(failOutcome);
    }
    const activeGen: number = this.generation;
    const handle: number = this.roomHandle;
    return new Promise<PollActionOutcome>((resolve) => {
      const dispatchStatus: number = DanmakuPollNativeBridge.pollManageAsync(
        handle,
        pollId,
        actionKind,
        (status: number, outPollId: string, safeDetail: string): void => {
          if (this.generation !== activeGen) {
            resolve({ ok: false, status: KERNEL_STATUS_INVALID_STATE, pollId: pollId, safeDetail: 'retired' });
            return;
          }
          resolve({
            ok: status === KERNEL_STATUS_OK,
            status: status,
            pollId: outPollId.length > 0 ? outPollId : pollId,
            safeDetail: safeDetail
          });
        }
      );
      if (dispatchStatus !== KERNEL_STATUS_OK) {
        resolve({
          ok: false,
          status: dispatchStatus,
          pollId: pollId,
          safeDetail: 'dispatch_failed'
        });
      }
    });
  }

  public requestPollDetailAsync(pollId: string, offset: number): Promise<PollDetailSnapshot> {
    if (!this.configured || this.roomHandle <= 0 || pollId.length === 0) {
      const failDetail: PollDetailSnapshot = {
        ok: false,
        status: KERNEL_STATUS_INVALID_ARGUMENT,
        pollId: pollId,
        nextOffset: -1,
        totalVoters: 0,
        hasMore: false,
        optionVoters: [],
        safeDetail: 'invalid_argument'
      };
      return Promise.resolve<PollDetailSnapshot>(failDetail);
    }
    const activeGen: number = this.generation;
    const handle: number = this.roomHandle;
    return new Promise<PollDetailSnapshot>((resolve) => {
      const dispatchStatus: number = DanmakuPollNativeBridge.pollRequestDetailAsync(
        handle,
        pollId,
        offset,
        (status: number, outPollId: string, detailJson: string, safeDetail: string): void => {
          if (this.generation !== activeGen) {
            resolve({
              ok: false,
              status: KERNEL_STATUS_INVALID_STATE,
              pollId: pollId,
              nextOffset: -1,
              totalVoters: 0,
              hasMore: false,
              optionVoters: [],
              safeDetail: 'retired'
            });
            return;
          }
          if (status !== KERNEL_STATUS_OK || detailJson.length === 0) {
            resolve({
              ok: false,
              status: status,
              pollId: outPollId.length > 0 ? outPollId : pollId,
              nextOffset: -1,
              totalVoters: 0,
              hasMore: false,
              optionVoters: [],
              safeDetail: safeDetail
            });
            return;
          }
          resolve(this.parsePollDetailJson(outPollId.length > 0 ? outPollId : pollId, detailJson, status, safeDetail));
        }
      );
      if (dispatchStatus !== KERNEL_STATUS_OK) {
        resolve({
          ok: false,
          status: dispatchStatus,
          pollId: pollId,
          nextOffset: -1,
          totalVoters: 0,
          hasMore: false,
          optionVoters: [],
          safeDetail: 'dispatch_failed'
        });
      }
    });
  }

  public exportPollSnapshot(pollId: string, format: number): NativePollExportResult {
    if (!this.configured || this.roomHandle <= 0 || pollId.length === 0) {
      return {
        status: KERNEL_STATUS_INVALID_STATE,
        content: ''
      };
    }
    const safeFmt: number = format === POLL_EXPORT_CSV ? POLL_EXPORT_CSV : POLL_EXPORT_JSON;
    return DanmakuPollNativeBridge.pollExportSnapshot(this.roomHandle, pollId, safeFmt);
  }

  public retire(): void {
    this.generation += 1;
    this.stopCooldownTimer();
    this.cooldownUntilMs = 0;
    const handle: number = this.roomHandle;
    const wasConfigured: boolean = this.configured;
    this.roomHandle = 0;
    this.configured = false;
    this.localIsHost = false;
    this.localIsCohost = false;
    this.hostIdentity = '';

    if (wasConfigured && handle > 0) {
      try {
        DanmakuPollNativeBridge.danmakuRetire(handle);
      } catch (err) {
        CohavoraLogger.debug(DP_LOG_TAG, 'retire.danmaku', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        DanmakuPollNativeBridge.pollRetire(handle);
      } catch (err) {
        CohavoraLogger.debug(DP_LOG_TAG, 'retire.poll', CohavoraLogger.formatSafeError(err as Object));
      }
    }

    this.activeDanmakuItems = [];
    this.danmakuPolicy = createDefaultDanmakuPolicy();
    this.pollSnapshot = createEmptyPollRoomSnapshot();
    this.notifyDanmakuItemsChanged();
    this.notifyDanmakuPolicyChanged();
    this.notifyPollStateChanged();
    this.listeners = [];
  }

  private handleLaunchedItem(raw: NativeDanmakuLaunchedItem): void {
    if (!this.danmakuPolicy.localVisible) {
      return;
    }
    const nowMs: number = Date.now();
    this.pruneExpiredItemsInternal(nowMs, false);

    const nextItem: DanmakuActiveItem = {
      trackIndex: raw.trackIndex,
      startTimeMs: raw.startTimeMs,
      durationMs: raw.durationMs,
      speedPxPerSec: raw.speedPxPerSec,
      estimatedWidthPx: raw.estimatedWidthPx,
      colorIndex: raw.colorIndex,
      sizeTier: raw.sizeTier,
      style: raw.style,
      isLocal: raw.isLocal,
      id: raw.id,
      senderIdentity: raw.senderIdentity,
      senderName: raw.senderName,
      text: raw.text
    };

    const nextList: Array<DanmakuActiveItem> = this.activeDanmakuItems.slice();
    if (nextList.length >= MAX_ACTIVE_DANMAKU_ITEMS) {
      nextList.splice(0, nextList.length - MAX_ACTIVE_DANMAKU_ITEMS + 1);
    }
    nextList.push(nextItem);
    this.activeDanmakuItems = nextList;
    this.notifyDanmakuItemsChanged();
  }

  private pruneExpiredItemsInternal(nowMs: number, notifyIfChanged: boolean): void {
    if (this.activeDanmakuItems.length === 0) {
      return;
    }
    const kept: Array<DanmakuActiveItem> = [];
    let removed: boolean = false;
    for (let i: number = 0; i < this.activeDanmakuItems.length; i++) {
      const it: DanmakuActiveItem = this.activeDanmakuItems[i];
      if (nowMs - it.startTimeMs < it.durationMs) {
        kept.push(it);
      } else {
        removed = true;
      }
    }
    if (removed) {
      this.activeDanmakuItems = kept;
      if (notifyIfChanged) {
        this.notifyDanmakuItemsChanged();
      }
    }
  }

  private handlePollStateJson(stateJson: string): void {
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(stateJson);
    if (root === null) {
      return;
    }
    const rawPolls: Array<Object> = JsonFieldReader.arr(root, 'polls');
    const parsedPolls: Array<PollViewSnapshot> = [];
    let activeUnvoted: number = 0;

    for (let i: number = 0; i < rawPolls.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawPolls[i]);
      if (rec === null) {
        continue;
      }
      const pollId: string = JsonFieldReader.str(rec, 'poll_id');
      if (pollId.length === 0) {
        continue;
      }
      const rawOptions: Array<Object> = JsonFieldReader.arr(rec, 'options');
      const parsedOptions: Array<PollOptionSnapshot> = [];
      for (let j: number = 0; j < rawOptions.length; j++) {
        const optRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawOptions[j]);
        if (optRec === null) {
          continue;
        }
        parsedOptions.push({
          index: JsonFieldReader.num(optRec, 'index', j),
          text: JsonFieldReader.str(optRec, 'text'),
          count: JsonFieldReader.num(optRec, 'count', 0),
          percentage: JsonFieldReader.num(optRec, 'percentage', 0),
          voters: JsonFieldReader.strList(optRec, 'voters')
        });
      }

      const myOptsRaw: Array<Object> = JsonFieldReader.arr(rec, 'my_options');
      const myOpts: Array<number> = [];
      for (let k: number = 0; k < myOptsRaw.length; k++) {
        const idxVal: number = Number(myOptsRaw[k]);
        if (Number.isFinite(idxVal)) {
          myOpts.push(Math.round(idxVal));
        }
      }

      const statusCode: number = JsonFieldReader.num(rec, 'status_code', POLL_STATUS_OPEN);
      const hasVoted: boolean = JsonFieldReader.bool(rec, 'has_voted', myOpts.length > 0);
      if (statusCode === POLL_STATUS_OPEN && !hasVoted) {
        activeUnvoted += 1;
      }

      parsedPolls.push({
        pollId: pollId,
        revision: JsonFieldReader.num(rec, 'rev', 0),
        title: JsonFieldReader.str(rec, 'title'),
        status: JsonFieldReader.str(rec, 'status', 'open'),
        statusCode: statusCode,
        choiceMode: JsonFieldReader.num(rec, 'choice_mode', POLL_CHOICE_SINGLE),
        minChoices: JsonFieldReader.num(rec, 'min_choices', 1),
        maxChoices: JsonFieldReader.num(rec, 'max_choices', 1),
        anonymous: JsonFieldReader.bool(rec, 'anonymous', false),
        allowChangeVote: JsonFieldReader.bool(rec, 'allow_change_vote', false),
        visibility: JsonFieldReader.num(rec, 'visibility', POLL_VISIBILITY_LIVE_PUBLIC),
        publishOnClose: JsonFieldReader.bool(rec, 'publish_on_close', false),
        createdAtMs: JsonFieldReader.num(rec, 'created_at_ms', 0),
        deadlineMs: JsonFieldReader.num(rec, 'deadline_ms', 0),
        creatorIdentity: JsonFieldReader.str(rec, 'creator_identity'),
        totalVoters: JsonFieldReader.num(rec, 'total_voters', 0),
        totalVotes: JsonFieldReader.num(rec, 'total_votes', 0),
        countsVisible: JsonFieldReader.bool(rec, 'counts_visible', true),
        hasVoted: hasVoted,
        myOptions: myOpts,
        options: parsedOptions
      });
    }

    const localIsHost: boolean = JsonFieldReader.bool(root, 'local_is_host', this.localIsHost);
    const localIsAuth: boolean = JsonFieldReader.bool(root, 'local_is_authority', this.localIsHost || this.localIsCohost);
    this.localIsHost = localIsHost;

    this.pollSnapshot = {
      version: JsonFieldReader.num(root, 'v', 1),
      epoch: JsonFieldReader.num(root, 'epoch', 0),
      roomRev: JsonFieldReader.num(root, 'room_rev', 0),
      localIsHost: localIsHost,
      localIsAuthority: localIsAuth,
      hostIdentity: this.hostIdentity,
      polls: parsedPolls,
      activeUnvotedCount: activeUnvoted
    };
    this.notifyPollStateChanged();
  }

  private parsePollDetailJson(
    pollId: string,
    detailJson: string,
    status: number,
    safeDetail: string
  ): PollDetailSnapshot {
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(detailJson);
    if (root === null) {
      return {
        ok: false,
        status: status,
        pollId: pollId,
        nextOffset: -1,
        totalVoters: 0,
        hasMore: false,
        optionVoters: [],
        safeDetail: safeDetail
      };
    }
    const rawOptVoters: Array<Object> = JsonFieldReader.arr(root, 'detail_option_voters');
    const optionVoters: Array<Array<string>> = [];
    for (let i: number = 0; i < rawOptVoters.length; i++) {
      const rowRaw: Object = rawOptVoters[i];
      const names: Array<string> = [];
      if (Array.isArray(rowRaw)) {
        const rowArr: Array<Object> = rowRaw as Array<Object>;
        for (let j: number = 0; j < rowArr.length; j++) {
          const s: string = String(rowArr[j] ?? '').trim();
          if (s.length > 0) {
            names.push(s);
          }
        }
      }
      optionVoters.push(names);
    }
    return {
      ok: JsonFieldReader.bool(root, 'ok', true),
      status: status,
      pollId: JsonFieldReader.str(root, 'detail_poll_id', ''),
      nextOffset: JsonFieldReader.num(root, 'detail_next_offset', -1),
      totalVoters: JsonFieldReader.num(root, 'detail_total_voters', 0),
      hasMore: JsonFieldReader.bool(root, 'detail_has_more', false),
      optionVoters: optionVoters,
      safeDetail: safeDetail
    };
  }

  private startCooldownTimer(durationMs: number): void {
    this.stopCooldownTimer();
    const safeMs: number = Math.max(50, durationMs);
    this.cooldownUntilMs = Date.now() + safeMs;
    this.notifyCooldownChanged(safeMs);
    const activeGen: number = this.generation;
    this.cooldownTimerId = setInterval(() => {
      if (this.generation !== activeGen) {
        this.stopCooldownTimer();
        return;
      }
      const rem: number = this.getCooldownRemainingMs();
      this.notifyCooldownChanged(rem);
      if (rem <= 0) {
        this.stopCooldownTimer();
      }
    }, 100);
  }

  private stopCooldownTimer(): void {
    if (this.cooldownTimerId >= 0) {
      clearInterval(this.cooldownTimerId);
      this.cooldownTimerId = -1;
    }
  }

  private notifyDanmakuItemsChanged(): void {
    const snap: Array<DanmakuActiveItem> = this.activeDanmakuItems.slice();
    for (let i: number = 0; i < this.listeners.length; i++) {
      const cb = this.listeners[i].onDanmakuItemsChanged;
      if (cb !== undefined) {
        cb(snap);
      }
    }
  }

  private notifyDanmakuPolicyChanged(): void {
    const snap: DanmakuPolicySnapshot = copyDanmakuPolicy(this.danmakuPolicy);
    for (let i: number = 0; i < this.listeners.length; i++) {
      const cb = this.listeners[i].onDanmakuPolicyChanged;
      if (cb !== undefined) {
        cb(snap);
      }
    }
  }

  private notifyCooldownChanged(remainingMs: number): void {
    for (let i: number = 0; i < this.listeners.length; i++) {
      const cb = this.listeners[i].onDanmakuCooldownChanged;
      if (cb !== undefined) {
        cb(remainingMs);
      }
    }
  }

  private notifyPollStateChanged(): void {
    const snap: PollRoomSnapshot = copyPollRoomSnapshot(this.pollSnapshot);
    for (let i: number = 0; i < this.listeners.length; i++) {
      const cb = this.listeners[i].onPollStateChanged;
      if (cb !== undefined) {
        cb(snap);
      }
    }
  }
}
