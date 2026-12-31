// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON, util } from '@kit.ArkTS';
import {
  CohavoraOhosNapiModule,
  RawNapiAttachmentFindKeyResult,
  RawNapiAttachmentRecoveryResult,
  RawNapiAttachmentStepListResult,
  RawNapiAttachmentValidation,
  RawNapiBiometricLogoutEffect,
  RawNapiBiometricPolicyDecision,
  RawNapiBiometricPolicyInput,
  RawNapiCallInviteSnapshot,
  RawNapiCallLiveKitMeta,
  RawNapiCallSessionMeta,
  RawNapiCallTransitionResult,
  RawNapiCatalogActiveMeetingResult,
  RawNapiCatalogBeginResult,
  RawNapiCatalogCompleteResult,
  RawNapiCatalogWriteBeginResult,
  RawNapiCatalogWriteCompleteResult,
  RawNapiChatParsedPacket,
  RawNapiEndpointEvaluateResult,
  RawNapiHapVerifyResult,
  RawNapiInboundTransferKey,
  RawNapiMediaIntentSnapshotResult,
  RawNapiMediaIntentTransitionResult,
  RawNapiMinutesExtractResult,
  RawNapiMinutesLine,
  RawNapiOhosVerifiedManifest,
  RawNapiOutboundCancelResult,
  RawNapiOutboundEnqueueResult,
  RawNapiOutboundPollResult,
  RawNapiOutboundResumeResult,
  RawNapiParticipantIdentityKey,
  RawNapiPresencePlanResult,
  RawNapiRcInput,
  RawNapiRcMessage,
  RawNapiRcPeer,
  RawNapiRcProjection,
  RawNapiRcRuntimeCallbacks,
  RawNapiRcScreenBinding,
  RawNapiRecorderSnapshot,
  RawNapiRecorderSnapshotResult,
  RawNapiSessionSnapshot,
  RawNapiSessionSnapshotResult,
  RawNapiSessionTransitionResult,
  RawNapiVoiceSelfAudioState
} from 'libcohavora_ohos_napi.so';
import { KernelNativeBridge } from './KernelNativeBridge';
import {
  CohavoraNativeAbiError,
  EXPECTED_BUSINESS_ABI_VERSION,
  KernelNetworkPathKind,
  NativeAccountScopeInfo,
  NativeAnnotationDrawEvent,
  NativeAttachmentFindKeyResult,
  NativeAttachmentRecoveryResult,
  NativeAttachmentStepListResult,
  NativeAuthHeaderEntry,
  NativeCallInviteSnapshot,
  NativeCallLiveKitMeta,
  NativeCallSessionMeta,
  NativeCallTransitionResult,
  NativeCatalogActiveMeetingResult,
  NativeCatalogBeginResult,
  NativeCatalogCompleteResult,
  NativeCatalogWriteBeginResult,
  NativeCatalogWriteCompleteResult,
  NativeChatAttachmentValidation,
  NativeChatParsedPacket,
  NativeControlInputEvent,
  NativeDeviceCheckResult,
  NativeInboundTransferKey,
  NativeMediaIntentInput,
  NativeMediaIntentResult,
  NativeMediaIntentSnapshot,
  NativeMediaIntentSnapshotV2,
  NativeMediaIntentTransitionResult,
  NativeMeetingCatalogResult,
  NativeOutboundCancelResult,
  NativeOutboundEnqueueResult,
  NativeOutboundPollResult,
  NativeOutboundResumeResult,
  NativeParticipantIdentityKey,
  NativePresencePlanResult,
  NativePresenceWatchResult,
  NativeRcInput,
  NativeRcMessage,
  NativeRcPeer,
  NativeRcPoint,
  NativeRcProjection,
  NativeRcRuntimeCallbacks,
  NativeRcScreenBinding,
  NativeRecorderConfig,
  NativeRecorderStateSnapshot,
  NativeRecorderStats,
  NativeRemoteControlGrant,
  NativeRetrySchedule,
  NativeSessionPolicy,
  NativeSessionStartConfig,
  NativeSessionStateSnapshot,
  NativeUpdateManifestInfo,
  NativeEndpointEvaluateResult
} from './NativeAbiContract';

const C_SESSION_EVENT_START_CONNECT: number = 1;
const C_SESSION_EVENT_CONNECTED: number = 2;
const C_SESSION_EVENT_DISCONNECTED_RECOVERABLE: number = 3;
const C_SESSION_EVENT_DISCONNECTED_FATAL: number = 4;
const C_SESSION_EVENT_LEAVE: number = 7;
const C_SESSION_EVENT_RESET: number = 8;

const C_MEDIA_ACTION_TOGGLE_MIC: number = 0;
const C_MEDIA_ACTION_TOGGLE_CAM: number = 1;
const C_MEDIA_ACTION_TOGGLE_SHARE: number = 2;

const C_RC_MSG_INPUT: number = 6;

class RecorderRecord {
  public readonly filePath: string;
  public readonly enableVideo: boolean;

  constructor(filePath: string, enableVideo: boolean) {
    this.filePath = filePath;
    this.enableVideo = enableVideo;
  }
}

class SessionLifecycleRecord {
  public sessionGeneration: number = 1;
  public roomGeneration: number = 0;
  public attempt: number = 0;
  public lastErrorCode: number = 0;
  public lastErrorMessage: string = '';
  public networkPathKind: number = KernelNetworkPathKind.NONE;
  public readonly policy: NativeSessionPolicy;

  constructor(policy: NativeSessionPolicy) {
    this.policy = policy;
  }
}

class RemoteControlRecord {
  public readonly roomHandle: number;
  public runtimeExt: Object | null = null;
  public grant: NativeRemoteControlGrant = {
    granted: false,
    controllerIdentity: '',
    targetIdentity: '',
    expiresAtMs: 0,
    allowAnnotation: false
  };
  public latestProjection: NativeRcProjection | null = null;

  constructor(roomHandle: number, runtimeExt: Object | null) {
    this.roomHandle = roomHandle;
    this.runtimeExt = runtimeExt;
  }
}

export interface NativeOhosVerifiedManifest {
  versionName: string;
  versionCode: number;
  bundleName: string;
  abi: string;
  size: number;
  sha256Hex: string;
  signerSha256?: string;
  releaseNotes: string;
  forceUpdate: boolean;
  publishedAtSec: number;
  expiresAtSec: number;
  updateAvailable: boolean;
  urls: Array<string>;
}

export interface NativeHapVerifyResult {
  ok: boolean;
  bundleName: string;
  versionCode: number;
  versionName: string;
  errorMessage: string;
}

export interface NativeDisconnectClassification {
  kind: string;
  kindCode: number;
  reasonCode: string;
  shouldNotifyUser: boolean;
  shouldSendBestEffortLeave: boolean;
}

export interface NativeBiometricPolicyInput {
  hasSavedToken: boolean;
  biometricProtected: boolean;
  deviceBiometricReady: boolean;
  lockedByUser: boolean;
  exitedFromError: boolean;
  rememberAccount: boolean;
  enrollPromptDismissed: boolean;
  isGuest: boolean;
  isColdStart: boolean;
  biometricPromptActive: boolean;
}

export interface NativeBiometricPolicyDecision {
  loginMode: number;
  logoutMode: number;
  shouldAutoPromptBiometric: boolean;
  shouldInvalidateBiometricBinding: boolean;
  shouldShowEnrollPrompt: boolean;
  showPasswordFormAndBiometricCardOnly: boolean;
  shouldHideUnprotectedResume: boolean;
}

export interface NativeBiometricLogoutEffect {
  shouldRevokeServerToken: boolean;
  shouldClearSavedCredentials: boolean;
  shouldClearBiometricBinding: boolean;
  shouldSetLockedByUser: boolean;
  shouldStopEventStream: boolean;
  shouldUnbindPushToken: boolean;
}

export interface NativeVoiceSelfAudioState {
  selfMuted: boolean;
  selfDeafened: boolean;
  preDeafenMuted: boolean;
}

/**
 * Fail-fast ArkTS -> NAPI bridge for src/business_c/cohavora_business_c.h.
 * Routes all business policies, FSM reducers, SHA-256/Base64/Ed25519 crypto,
 * and orchestration coordinators to libcohavora_ohos_napi.so.
 */
export class BusinessNativeBridge {
  private static readonly recorderRecords: Map<number, RecorderRecord> = new Map<number, RecorderRecord>();
  private static readonly sessionRecords: Map<number, SessionLifecycleRecord> =
    new Map<number, SessionLifecycleRecord>();
  private static readonly rcRecords: Map<number, RemoteControlRecord> = new Map<number, RemoteControlRecord>();
  private static sharedMediaIntentHandle: number = 0;
  private static sharedMediaIntentGen: number = 0;

  private static mod(op: string): CohavoraOhosNapiModule {
    return KernelNativeBridge.requireNativeModule(op);
  }

  public static verifyBusinessAbiCompatibility(): number {
    const version: number = BusinessNativeBridge
      .mod('businessAbiVersion')
      .businessAbiVersion();
    if (version !== EXPECTED_BUSINESS_ABI_VERSION) {
      throw new CohavoraNativeAbiError(
        'verifyBusinessAbiCompatibility',
        `Business C ABI version mismatch: expected ${EXPECTED_BUSINESS_ABI_VERSION}, got ${version}`,
        version
      );
    }
    return version;
  }

  public static businessAbiVersion(): number {
    return BusinessNativeBridge.mod('businessAbiVersion').businessAbiVersion();
  }

  public static businessAbiTag(): string {
    return BusinessNativeBridge.mod('businessAbiTag').businessAbiTag();
  }

  public static recorderCreate(config: NativeRecorderConfig): number {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('recorderCreate');
    const cleanPrefix: string = mod.recorderSanitizeMeetingId(config.filePrefix);
    const filename: string = mod.recorderBuildDefaultFilename(cleanPrefix, `${Date.now()}`);
    const sep: string = config.outputDir.endsWith('/') ? '' : '/';
    const fullPath: string = `${config.outputDir}${sep}${filename}`;
    const record = new RecorderRecord(fullPath, config.recordVideo);
    const recExt: Object | null = mod.recorderCreate();
    if (recExt === null) {
      throw new CohavoraNativeAbiError('recorderCreate', 'Failed to allocate native recorder.');
    }
    let handle: number = 0;
    try {
      handle = KernelNativeBridge.registerExternalHandle(recExt);
      BusinessNativeBridge.recorderRecords.set(handle, record);
      return handle;
    } catch (err) {
      if (handle > 0) {
        BusinessNativeBridge.recorderRecords.delete(handle);
        KernelNativeBridge.releaseExternalHandle(handle);
      }
      mod.recorderDestroy(recExt);
      throw err as Error;
    }
  }

  public static recorderDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    BusinessNativeBridge.recorderRecords.delete(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('recorderDestroy').recorderDestroy(ext);
    }
  }

  public static recorderStart(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderStart', handle);
    const rec: RecorderRecord | undefined = BusinessNativeBridge.recorderRecords.get(handle);
    const targetPath: string = rec !== undefined ? rec.filePath : `/data/storage/el2/base/haps/entry/files/rec_${Date.now()}.wav`;
    const rc: number = BusinessNativeBridge
      .mod('recorderStart')
      .recorderStart(ext, targetPath, { enableBackgroundThread: true, frameMs: 20 });
    KernelNativeBridge.assertStatus('recorderStart', rc);
  }

  public static recorderStop(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderStop', handle);
    const res = BusinessNativeBridge.mod('recorderStop').recorderStop(ext);
    KernelNativeBridge.assertStatus('recorderStop', res.status);
  }

  public static recorderSetStateCallback(
    handle: number,
    onStateChanged: ((state: number, detail: string) => void) | null
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderSetStateCallback', handle);
    const adapter: ((snapshot: RawNapiRecorderSnapshot, filePath: string, lastError: string) => void) | null =
      onStateChanged !== null
        ? (snapshot: RawNapiRecorderSnapshot, filePath: string, lastError: string): void => {
            onStateChanged(snapshot.state, lastError.length > 0 ? lastError : filePath);
          }
        : null;
    const rc: number = BusinessNativeBridge
      .mod('recorderSetStateCallback')
      .recorderSetStateCallback(ext, adapter);
    KernelNativeBridge.assertStatus('recorderSetStateCallback', rc);
  }

  public static recorderSetStateSnapshotCallback(
    handle: number,
    onStateChanged: ((snapshot: NativeRecorderStateSnapshot, filePath: string, lastError: string) => void) | null
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderSetStateCallback', handle);
    const adapter: ((snapshot: RawNapiRecorderSnapshot, filePath: string, lastError: string) => void) | null =
      onStateChanged !== null
        ? (snapshot: RawNapiRecorderSnapshot, filePath: string, lastError: string): void => {
            const snapCopy: NativeRecorderStateSnapshot = {
              state: snapshot.state,
              durationMs: snapshot.durationMs,
              dataBytesWritten: snapshot.dataBytesWritten,
              totalBytesWritten: snapshot.totalBytesWritten,
              droppedSamples: snapshot.droppedSamples
            };
            onStateChanged(snapCopy, filePath, lastError);
          }
        : null;
    const rc: number = BusinessNativeBridge
      .mod('recorderSetStateCallback')
      .recorderSetStateCallback(ext, adapter);
    KernelNativeBridge.assertStatus('recorderSetStateCallback', rc);
  }

  public static recorderPause(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderPause', handle);
    const rc: number = BusinessNativeBridge.mod('recorderPause').recorderPause(ext);
    KernelNativeBridge.assertStatus('recorderPause', rc);
  }

  public static recorderResume(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderResume', handle);
    const rc: number = BusinessNativeBridge.mod('recorderResume').recorderResume(ext);
    KernelNativeBridge.assertStatus('recorderResume', rc);
  }

  public static recorderFlushPendingFrames(handle: number, maxFrames: number = 0): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderFlushPendingFrames', handle);
    const res = BusinessNativeBridge
      .mod('recorderFlushPendingFrames')
      .recorderFlushPendingFrames(ext, maxFrames);
    KernelNativeBridge.assertStatus('recorderFlushPendingFrames', res.status);
    return res.flushedFrames;
  }

  public static recorderPushRemotePcm16(
    handle: number,
    speakerKey: string,
    pcmBuffer: ArrayBuffer,
    sampleRate: number,
    channels: number
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderFeedRemotePcm', handle);
    const frames: number = Math.floor(pcmBuffer.byteLength / Math.max(1, channels * 2));
    BusinessNativeBridge
      .mod('recorderFeedRemotePcm')
      .recorderFeedRemotePcm(ext, speakerKey, pcmBuffer, frames, sampleRate, channels);
  }

  public static recorderPushAudioPcm16(
    handle: number,
    pcmBuffer: ArrayBuffer,
    sampleRate: number,
    channels: number,
    _ptsUs: number
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderFeedLocalPcm', handle);
    const frames: number = Math.floor(pcmBuffer.byteLength / Math.max(1, channels * 2));
    const rc: number = BusinessNativeBridge
      .mod('recorderFeedLocalPcm')
      .recorderFeedLocalPcm(ext, pcmBuffer, frames, sampleRate, channels);
    KernelNativeBridge.assertStatus('recorderFeedLocalPcm', rc);
  }

  public static recorderGetStats(handle: number): NativeRecorderStats {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('recorderGetSnapshot', handle);
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('recorderGetSnapshot');
    const active: boolean = mod.recorderIsActive(ext);
    const snapRes: RawNapiRecorderSnapshotResult = mod.recorderGetSnapshot(ext);
    return {
      active: active,
      durationMs: snapRes.snapshot.durationMs,
      bytesWritten: snapRes.snapshot.totalBytesWritten,
      segmentCount: active || snapRes.snapshot.totalBytesWritten > 0 ? 1 : 0,
      lastSegmentPath: snapRes.filePath,
      lastError: snapRes.lastError
    };
  }

  public static sessionLifecycleCreate(policy: NativeSessionPolicy): number {
    BusinessNativeBridge.verifyBusinessAbiCompatibility();
    const ext: Object | null = BusinessNativeBridge
      .mod('sessionLifecycleCreate')
      .sessionLifecycleCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('sessionLifecycleCreate', 'Native session lifecycle was null.');
    }
    const handle: number = KernelNativeBridge.registerExternalHandle(ext);
    BusinessNativeBridge.sessionRecords.set(handle, new SessionLifecycleRecord(policy));
    return handle;
  }

  public static sessionLifecycleDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    BusinessNativeBridge.sessionRecords.delete(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('sessionLifecycleDestroy').sessionLifecycleDestroy(ext);
    }
  }

  public static sessionLifecycleDispatch(
    handle: number,
    eventType: number,
    errorCode: number,
    errorMessage: string,
    networkPathKind: number
  ): NativeSessionStateSnapshot {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleDispatch', handle);
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('sessionLifecycleBegin');
    const rec: SessionLifecycleRecord = BusinessNativeBridge.sessionRecords.get(handle)
      ?? new SessionLifecycleRecord({
        reconnectMaxAttempts: 5,
        reconnectBaseDelayMs: 1000,
        reconnectMaxDelayMs: 12000,
        connectTimeoutMs: 12000
      });
    BusinessNativeBridge.sessionRecords.set(handle, rec);

    const prevPresent: number = rec.networkPathKind === KernelNetworkPathKind.NONE ? 1 : 2;
    const currPresent: number = networkPathKind === KernelNetworkPathKind.NONE ? 1 : 2;
    mod.networkObservePath(prevPresent, currPresent, rec.networkPathKind !== networkPathKind);
    rec.networkPathKind = networkPathKind;

    let res: RawNapiSessionTransitionResult | null = null;
    if (eventType === C_SESSION_EVENT_START_CONNECT) {
      rec.sessionGeneration += 1;
      rec.attempt = 0;
      res = mod.sessionLifecycleBegin(ext, {
        sessionGeneration: rec.sessionGeneration,
        startupMode: 1,
        reconnectPolicy: 0,
        audioRequirement: 1,
        videoRequirement: 0,
        encryptionRequired: false
      });
    } else if (eventType === C_SESSION_EVENT_CONNECTED) {
      rec.attempt = 0;
      rec.roomGeneration += 1;
      res = mod.sessionLifecycleOnRoomConnected(ext, rec.sessionGeneration, rec.roomGeneration);
    } else if (eventType === C_SESSION_EVENT_DISCONNECTED_RECOVERABLE) {
      rec.attempt += 1;
      rec.lastErrorCode = errorCode;
      rec.lastErrorMessage = errorMessage;
      res = mod.sessionLifecycleOnReconnecting(ext, rec.sessionGeneration);
    } else if (eventType === C_SESSION_EVENT_DISCONNECTED_FATAL) {
      rec.lastErrorCode = errorCode;
      rec.lastErrorMessage = errorMessage;
      res = mod.sessionLifecycleOnConnectFailed(ext, rec.sessionGeneration);
    } else if (eventType === C_SESSION_EVENT_LEAVE || eventType === C_SESSION_EVENT_RESET) {
      res = mod.sessionLifecycleOnCancelOrLeave(ext, rec.sessionGeneration);
      mod.sessionLifecycleCompleteTeardown(ext, rec.sessionGeneration);
    }

    if (res !== null) {
      return BusinessNativeBridge.mapSessionSnapshot(res.snapshot, rec);
    }
    return BusinessNativeBridge.sessionLifecycleGetState(handle);
  }

  public static sessionLifecycleGetState(handle: number): NativeSessionStateSnapshot {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleSnapshotGet', handle);
    const snapRes: RawNapiSessionSnapshotResult = BusinessNativeBridge
      .mod('sessionLifecycleSnapshotGet')
      .sessionLifecycleSnapshotGet(ext);
    const rec: SessionLifecycleRecord | undefined = BusinessNativeBridge.sessionRecords.get(handle);
    return BusinessNativeBridge.mapSessionSnapshot(snapRes.snapshot, rec);
  }

  public static mediaIntentEvaluate(input: NativeMediaIntentInput): NativeMediaIntentResult {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('mediaIntentBeginSession');
    if (BusinessNativeBridge.sharedMediaIntentHandle <= 0) {
      const ext: Object | null = mod.mediaIntentCreate();
      if (ext === null) {
        throw new CohavoraNativeAbiError('mediaIntentCreate', 'Native media intent was null.');
      }
      BusinessNativeBridge.sharedMediaIntentHandle = KernelNativeBridge.registerExternalHandle(ext);
    }
    const intentExt: Object = KernelNativeBridge.resolveExternalHandle(
      'mediaIntentEvaluate',
      BusinessNativeBridge.sharedMediaIntentHandle
    );

    if (!input.permissionGranted && (
      input.action === C_MEDIA_ACTION_TOGGLE_MIC ||
      input.action === C_MEDIA_ACTION_TOGGLE_CAM
    )) {
      mod.mediaIntentOnPermissionDenied(
        intentExt,
        Math.max(1, BusinessNativeBridge.sharedMediaIntentGen),
        input.action === C_MEDIA_ACTION_TOGGLE_CAM
      );
      return {
        allowed: false,
        effectiveValue: false,
        reasonCode: 1,
        reasonMessage: 'Required device permission is missing.',
        requiresPermissionPrompt: true
      };
    }

    if (BusinessNativeBridge.sharedMediaIntentGen === 0) {
      BusinessNativeBridge.sharedMediaIntentGen = 1;
      mod.mediaIntentBeginSession(
        intentExt,
        BusinessNativeBridge.sharedMediaIntentGen,
        0,
        input.requestedValue,
        input.requestedValue,
        'default'
      );
    }

    let tr: RawNapiMediaIntentTransitionResult;
    const gen: number = BusinessNativeBridge.sharedMediaIntentGen;
    if (input.action === C_MEDIA_ACTION_TOGGLE_MIC) {
      tr = mod.mediaIntentSetUserMicDesired(intentExt, gen, input.requestedValue);
      return {
        allowed: tr.accepted,
        effectiveValue: tr.snapshot.micEffective,
        reasonCode: tr.accepted ? 0 : 2,
        reasonMessage: tr.accepted ? '' : 'Microphone intent rejected by native policy.',
        requiresPermissionPrompt: false
      };
    }
    if (input.action === C_MEDIA_ACTION_TOGGLE_CAM) {
      if (!input.hasHardwareDevice && input.requestedValue) {
        return {
          allowed: false,
          effectiveValue: false,
          reasonCode: 3,
          reasonMessage: 'Camera device unavailable.',
          requiresPermissionPrompt: false
        };
      }
      tr = mod.mediaIntentSetUserCamDesired(intentExt, gen, input.requestedValue, false, '');
      return {
        allowed: tr.accepted,
        effectiveValue: tr.snapshot.camEffective,
        reasonCode: tr.accepted ? 0 : 2,
        reasonMessage: tr.accepted ? '' : 'Camera intent rejected by native policy.',
        requiresPermissionPrompt: false
      };
    }
    if (input.action === C_MEDIA_ACTION_TOGGLE_SHARE) {
      if (!input.roomConnected && input.requestedValue) {
        return {
          allowed: false,
          effectiveValue: false,
          reasonCode: 4,
          reasonMessage: 'Room not connected.',
          requiresPermissionPrompt: false
        };
      }
      tr = input.requestedValue
        ? mod.mediaIntentOnShareStarted(intentExt, gen, 0)
        : mod.mediaIntentOnShareStopped(intentExt, gen);
      return {
        allowed: tr.accepted,
        effectiveValue: tr.snapshot.shareActive,
        reasonCode: tr.accepted ? 0 : 2,
        reasonMessage: tr.accepted ? '' : 'Screen share transition rejected.',
        requiresPermissionPrompt: false
      };
    }
    return {
      allowed: true,
      effectiveValue: input.requestedValue,
      reasonCode: 0,
      reasonMessage: '',
      requiresPermissionPrompt: false
    };
  }

  public static remoteControlCreate(
    roomHandle: number,
    callbacks?: NativeRcRuntimeCallbacks
  ): number {
    KernelNativeBridge.assertHandle('remoteControlCreate', roomHandle);
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('rcRuntimeCreate');
    const holder: Array<RemoteControlRecord | null> = [null];
    const nativeCallbacks: RawNapiRcRuntimeCallbacks = {
      sendWire: callbacks?.sendWire,
      peerCurrent: callbacks?.peerCurrent,
      querySurface: callbacks?.querySurface,
      newId: callbacks?.newId,
      onProjection: (proj: RawNapiRcProjection): void => {
        const mapped: NativeRcProjection = {
          state: proj.state,
          reason: proj.reason,
          peer: proj.peer,
          request: proj.request,
          grant: proj.grant,
          track: proj.track,
          width: proj.width,
          height: proj.height,
          inputEpoch: proj.inputEpoch,
          inputPaused: proj.inputPaused,
          controllerPaused: proj.controllerPaused,
          hosting: proj.hosting,
          capabilities: {
            controllerStatus: proj.capabilities.controllerStatus,
            hostStatus: proj.capabilities.hostStatus,
            controllerKeys: proj.capabilities.controllerKeys
          }
        };
        const recRef: RemoteControlRecord | null = holder[0];
        if (recRef !== null) {
          recRef.latestProjection = mapped;
        }
        callbacks?.onProjection?.(mapped);
      },
      queryCapabilities: callbacks?.queryCapabilities,
      inputStart: callbacks?.inputStart,
      inputSubmit: callbacks?.inputSubmit,
      inputPause: callbacks?.inputPause,
      inputStatus: callbacks?.inputStatus,
      inputStop: callbacks?.inputStop
    };
    const runtimeExt: Object | null = mod.rcRuntimeCreate(nativeCallbacks);
    if (runtimeExt === null) {
      throw new CohavoraNativeAbiError('rcRuntimeCreate', 'Native RC runtime was null.');
    }
    const id: number = KernelNativeBridge.registerExternalHandle(runtimeExt);
    const rec: RemoteControlRecord = new RemoteControlRecord(roomHandle, runtimeExt);
    holder[0] = rec;
    BusinessNativeBridge.rcRecords.set(id, rec);
    return id;
  }

  public static remoteControlDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    BusinessNativeBridge.rcRecords.delete(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('rcRuntimeDestroy').rcRuntimeDestroy(ext);
    }
  }

  public static remoteControlSetGrant(handle: number, grant: NativeRemoteControlGrant): void {
    const rec: RemoteControlRecord | undefined = BusinessNativeBridge.rcRecords.get(handle);
    if (rec === undefined) {
      throw new CohavoraNativeAbiError('remoteControlSetGrant', `Invalid remote control handle: ${handle}`, handle);
    }
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('rcAcceptsGrant');
    if (grant.granted) {
      const msg: RawNapiRcMessage = {
        kind: 2,
        request: 'req',
        grant: grant.controllerIdentity,
        track: grant.targetIdentity,
        share: grant.targetIdentity,
        epoch: 1,
        sequence: 1,
        challenge: 1,
        width: 1920,
        height: 1080,
        input: { kind: 0, x: 0, y: 0, code: 0, down: false, extended: false },
        inputEpoch: 1,
        paused: false
      };
      mod.rcAcceptsGrant(msg);
      if (rec.runtimeExt !== null) {
        mod.rcRuntimeActivate(rec.runtimeExt, grant.controllerIdentity, mod.rcNowMs());
      }
    } else if (rec.runtimeExt !== null) {
      mod.rcRuntimeStop(rec.runtimeExt, 1);
    }
    rec.grant = grant;
  }

  public static remoteControlGetGrant(handle: number): NativeRemoteControlGrant {
    const rec: RemoteControlRecord | undefined = BusinessNativeBridge.rcRecords.get(handle);
    if (rec === undefined) {
      throw new CohavoraNativeAbiError('remoteControlGetGrant', `Invalid remote control handle: ${handle}`, handle);
    }
    return rec.grant;
  }

  public static rcNowMs(): number {
    return BusinessNativeBridge.mod('rcNowMs').rcNowMs();
  }

  public static rcInputValid(input: NativeRcInput): boolean {
    return BusinessNativeBridge.mod('rcInputValid').rcInputValid(input);
  }

  public static rcMatchesGrantedSurface(grant: NativeRcMessage, candidate: NativeRcMessage): boolean {
    return BusinessNativeBridge.mod('rcMatchesGrantedSurface').rcMatchesGrantedSurface(grant, candidate);
  }

  public static rcClassifyInputAdmission(
    expectedEpoch: number,
    incomingEpoch: number,
    pausedEpoch: number,
    inputEpoch: number
  ): number {
    return BusinessNativeBridge
      .mod('rcClassifyInputAdmission')
      .rcClassifyInputAdmission(expectedEpoch, incomingEpoch, pausedEpoch, inputEpoch);
  }

  public static rcClassifySequence(previousSequence: number, incomingSequence: number): number {
    return BusinessNativeBridge
      .mod('rcClassifySequence')
      .rcClassifySequence(previousSequence, incomingSequence);
  }

  public static rcNormalizePointer(
    x: number,
    y: number,
    left: number,
    top: number,
    width: number,
    height: number
  ): NativeRcPoint {
    return BusinessNativeBridge
      .mod('rcNormalizePointer')
      .rcNormalizePointer(x, y, left, top, width, height);
  }

  public static rcMapAbsolute(
    normX: number,
    normY: number,
    binding: NativeRcScreenBinding,
    viewportX: number,
    viewportY: number,
    viewportWidth: number,
    viewportHeight: number
  ): NativeRcPoint {
    return BusinessNativeBridge
      .mod('rcMapAbsolute')
      .rcMapAbsolute(normX, normY, binding, viewportX, viewportY, viewportWidth, viewportHeight);
  }

  public static rcRuntimeState(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeState', handle);
    return BusinessNativeBridge.mod('rcRuntimeState').rcRuntimeState(ext);
  }

  public static rcRuntimeGetProjection(handle: number): NativeRcProjection | null {
    const rec: RemoteControlRecord | undefined = BusinessNativeBridge.rcRecords.get(handle);
    return rec !== undefined ? rec.latestProjection : null;
  }

  public static rcRuntimeRequest(
    handle: number,
    peer: NativeRcPeer,
    trackSid: string,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeRequest', handle);
    return BusinessNativeBridge.mod('rcRuntimeRequest').rcRuntimeRequest(ext, peer, trackSid, nowMs);
  }

  public static rcRuntimeConsent(
    handle: number,
    requestId: string,
    allow: boolean,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeConsent', handle);
    return BusinessNativeBridge.mod('rcRuntimeConsent').rcRuntimeConsent(ext, requestId, allow, nowMs);
  }

  public static rcRuntimeActivate(
    handle: number,
    grantId: string,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeActivate', handle);
    return BusinessNativeBridge.mod('rcRuntimeActivate').rcRuntimeActivate(ext, grantId, nowMs);
  }

  public static rcRuntimeReceive(
    handle: number,
    message: NativeRcMessage,
    peer: NativeRcPeer,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeReceive', handle);
    return BusinessNativeBridge.mod('rcRuntimeReceive').rcRuntimeReceive(ext, message, peer, nowMs);
  }

  public static rcRuntimeInput(
    handle: number,
    input: NativeRcInput,
    grantId: string | null,
    nowMs: number,
    inputEpoch: number
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeInput', handle);
    return BusinessNativeBridge.mod('rcRuntimeInput').rcRuntimeInput(ext, input, grantId, nowMs, inputEpoch);
  }

  public static rcRuntimePause(
    handle: number,
    paused: boolean,
    grantId: string | null,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimePause', handle);
    return BusinessNativeBridge.mod('rcRuntimePause').rcRuntimePause(ext, paused, grantId, nowMs);
  }

  public static rcRuntimeTick(
    handle: number,
    nowMs: number = BusinessNativeBridge.rcNowMs()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeTick', handle);
    return BusinessNativeBridge.mod('rcRuntimeTick').rcRuntimeTick(ext, nowMs);
  }

  public static rcRuntimeStop(handle: number, reason: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcRuntimeStop', handle);
    return BusinessNativeBridge.mod('rcRuntimeStop').rcRuntimeStop(ext, reason);
  }

  public static rcDecodeWireMessage(wire: ArrayBuffer): NativeRcMessage | null {
    const res = BusinessNativeBridge.mod('rcDecodeMessage').rcDecodeMessage(wire);
    if (res.status !== 0 || res.message === null) {
      return null;
    }
    const m: RawNapiRcMessage = res.message;
    const mappedInput: NativeRcInput = {
      kind: m.input.kind,
      x: m.input.x,
      y: m.input.y,
      code: m.input.code,
      down: m.input.down,
      extended: m.input.extended
    };
    return {
      kind: m.kind,
      request: m.request,
      grant: m.grant,
      track: m.track,
      share: m.share,
      epoch: m.epoch,
      sequence: m.sequence,
      challenge: m.challenge,
      width: m.width,
      height: m.height,
      input: mappedInput,
      inputEpoch: m.inputEpoch,
      paused: m.paused
    };
  }

  public static rcInputShaperCreate(): number {
    const ext: Object | null = BusinessNativeBridge.mod('rcInputShaperCreate').rcInputShaperCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('rcInputShaperCreate', 'Native RC input shaper was null.');
    }
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static rcInputShaperDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('rcInputShaperDestroy').rcInputShaperDestroy(ext);
    }
  }

  public static rcInputShaperReset(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcInputShaperReset', handle);
    BusinessNativeBridge.mod('rcInputShaperReset').rcInputShaperReset(ext);
  }

  public static rcInputShaperOffer(
    handle: number,
    input: NativeRcInput,
    nowMs: number,
    softBackpressure: boolean
  ): Array<NativeRcInput> {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcInputShaperOffer', handle);
    const rawIn: RawNapiRcInput = {
      kind: input.kind,
      x: input.x,
      y: input.y,
      code: input.code,
      down: input.down,
      extended: input.extended
    };
    const res = BusinessNativeBridge
      .mod('rcInputShaperOffer')
      .rcInputShaperOffer(ext, rawIn, nowMs, softBackpressure);
    KernelNativeBridge.assertStatus('rcInputShaperOffer', res.status);
    const out: Array<NativeRcInput> = [];
    for (let i: number = 0; i < res.items.length; i++) {
      const item: RawNapiRcInput = res.items[i];
      out.push({
        kind: item.kind,
        x: item.x,
        y: item.y,
        code: item.code,
        down: item.down,
        extended: item.extended
      });
    }
    return out;
  }

  public static rcInputShaperFlush(
    handle: number,
    nowMs: number,
    softBackpressure: boolean
  ): Array<NativeRcInput> {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('rcInputShaperFlush', handle);
    const res = BusinessNativeBridge
      .mod('rcInputShaperFlush')
      .rcInputShaperFlush(ext, nowMs, softBackpressure);
    KernelNativeBridge.assertStatus('rcInputShaperFlush', res.status);
    const out: Array<NativeRcInput> = [];
    for (let i: number = 0; i < res.items.length; i++) {
      const item: RawNapiRcInput = res.items[i];
      out.push({
        kind: item.kind,
        x: item.x,
        y: item.y,
        code: item.code,
        down: item.down,
        extended: item.extended
      });
    }
    return out;
  }

  public static remoteControlEncodeInputEvent(event: NativeControlInputEvent): ArrayBuffer {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('rcEncodeMessage');
    const msg: RawNapiRcMessage = {
      kind: C_RC_MSG_INPUT,
      request: 'rc',
      grant: 'grant',
      track: 'share',
      share: 'share',
      epoch: 1,
      sequence: Math.max(1, event.timestampMs),
      challenge: 0,
      width: Math.max(0, Math.round(event.deltaX)),
      height: Math.max(0, Math.round(event.deltaY)),
      input: {
        kind: event.eventType,
        x: Math.max(0, Math.min(65535, Math.round(event.normalizedX * 65535))),
        y: Math.max(0, Math.min(65535, Math.round(event.normalizedY * 65535))),
        code: event.keyCode,
        down: event.eventType === 0 || event.eventType === 3,
        extended: false
      },
      inputEpoch: 1,
      paused: false
    };
    const wireRes = mod.rcEncodeMessage(msg);
    if (wireRes.status === 0 && wireRes.wire !== null) {
      const out: Uint8Array = new Uint8Array(wireRes.wire.byteLength);
      out.set(wireRes.wire);
      return out.buffer;
    }
    const enc: util.TextEncoder = new util.TextEncoder();
    return enc.encodeInto(JSON.stringify(event)).buffer;
  }

  public static remoteControlDecodeInputEvent(payload: ArrayBuffer): NativeControlInputEvent {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('rcDecodeMessage');
    const res = mod.rcDecodeMessage(payload);
    if (res.status === 0 && res.message !== null) {
      const m: RawNapiRcMessage = res.message;
      return {
        eventType: m.input.kind,
        normalizedX: m.input.x / 65535.0,
        normalizedY: m.input.y / 65535.0,
        deltaX: m.width,
        deltaY: m.height,
        keyCode: m.input.code,
        text: '',
        timestampMs: m.sequence
      };
    }
    const dec: util.TextDecoder = util.TextDecoder.create('utf-8');
    const txt: string = dec.decodeToString(new Uint8Array(payload));
    return JSON.parse(txt) as NativeControlInputEvent;
  }

  public static annotationEncodeDrawEvent(event: NativeAnnotationDrawEvent): ArrayBuffer {
    BusinessNativeBridge
      .mod('annotationValidEnvelope')
      .annotationValidEnvelope(event.authorId, event.targetStreamId, event.targetStreamId, 1, true);
    const enc: util.TextEncoder = new util.TextEncoder();
    const bytes: Uint8Array = enc.encodeInto(JSON.stringify(event));
    const copy: Uint8Array = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    return copy.buffer;
  }

  public static annotationDecodeDrawEvent(payload: ArrayBuffer): NativeAnnotationDrawEvent {
    const dec: util.TextDecoder = util.TextDecoder.create('utf-8');
    const txt: string = dec.decodeToString(new Uint8Array(payload));
    return JSON.parse(txt) as NativeAnnotationDrawEvent;
  }

  public static chatAttachmentValidateAndHash(
    filePath: string,
    mimeType: string,
    maxBytes: number
  ): NativeChatAttachmentValidation {
    const res: RawNapiAttachmentValidation = BusinessNativeBridge
      .mod('chatValidateAndHashFileSync')
      .chatValidateAndHashFileSync(filePath, mimeType, maxBytes);
    return {
      valid: res.valid,
      mimeType: res.mimeType.length > 0 ? res.mimeType : (mimeType.length > 0 ? mimeType : 'application/octet-stream'),
      sizeBytes: res.sizeBytes,
      sha256Hex: res.sha256Hex,
      base64Preview: res.base64Preview,
      errorMessage: res.errorMessage
    };
  }

  public static async chatAttachmentValidateAndHashAsync(
    filePath: string,
    mimeType: string,
    maxBytes: number
  ): Promise<NativeChatAttachmentValidation> {
    const res: RawNapiAttachmentValidation = await BusinessNativeBridge
      .mod('chatValidateAndHashFileAsync')
      .chatValidateAndHashFileAsync(filePath, mimeType, maxBytes);
    return {
      valid: res.valid,
      mimeType: res.mimeType.length > 0 ? res.mimeType : (mimeType.length > 0 ? mimeType : 'application/octet-stream'),
      sizeBytes: res.sizeBytes,
      sha256Hex: res.sha256Hex,
      base64Preview: res.base64Preview,
      errorMessage: res.errorMessage
    };
  }

  public static chatAttachmentSha256Hex(payload: ArrayBuffer): string {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('chatComputeSha256');
    const digest: Uint8Array | null = mod.chatComputeSha256(payload);
    if (digest === null) {
      return '';
    }
    return mod.chatFormatSha256HexLower(digest);
  }

  public static chatAttachmentBase64Encode(payload: ArrayBuffer): string {
    return BusinessNativeBridge.mod('chatEncodeBase64').chatEncodeBase64(payload);
  }

  public static chatAttachmentBase64Decode(encoded: string): ArrayBuffer {
    const bytes: Uint8Array | null = BusinessNativeBridge
      .mod('chatDecodeBase64Strict')
      .chatDecodeBase64Strict(encoded);
    if (bytes === null) {
      return new ArrayBuffer(0);
    }
    const copy: Uint8Array = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    return copy.buffer;
  }

  public static accountScopeBuild(serverBaseUrl: string, userId: string): NativeAccountScopeInfo {
    const scopeKey: string = BusinessNativeBridge
      .mod('accountServiceScope')
      .accountServiceScope(serverBaseUrl, userId);
    const normalized: string = BusinessNativeBridge.authPolicyNormalizeBaseUrl(serverBaseUrl, true);
    const cleanScope: string = scopeKey.length > 0 ? scopeKey : `${normalized}|${userId}`;
    return {
      serverKey: normalized,
      userId: userId,
      scopeKey: cleanScope,
      storagePrefix: `acct_${cleanScope.replace(/[^a-zA-Z0-9_-]/g, '_')}`
    };
  }

  public static authPolicyBuildHeaders(
    token: string,
    operationId: string,
    extraUserAgent: string
  ): Array<NativeAuthHeaderEntry> {
    BusinessNativeBridge.mod('businessAbiVersion').businessAbiVersion();
    const out: Array<NativeAuthHeaderEntry> = [];
    if (operationId.length > 0) {
      out.push({ name: 'operationID', value: operationId });
    }
    if (token.length > 0) {
      out.push({ name: 'token', value: token });
    }
    if (extraUserAgent.length > 0) {
      out.push({ name: 'X-Cohavora-Client', value: extraUserAgent });
    }
    return out;
  }

  public static authPolicyNormalizeBaseUrl(rawUrl: string, allowCleartext: boolean): string {
    BusinessNativeBridge.mod('businessAbiVersion').businessAbiVersion();
    let trimmed: string = rawUrl.trim();
    while (trimmed.endsWith('/')) {
      trimmed = trimmed.substring(0, trimmed.length - 1);
    }
    const lower: string = trimmed.toLowerCase();
    if (lower.startsWith('https://')) {
      return trimmed;
    }
    if (lower.startsWith('http://') && allowCleartext) {
      return trimmed;
    }
    return '';
  }

  public static userEventRetryNext(
    attempt: number,
    statusCode: number,
    errorMessage: string
  ): NativeRetrySchedule {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('eventsRetryDelayMs');
    const rejV2: number = BusinessNativeBridge.authClassifyRejectionV2(statusCode, 0, errorMessage);
    const recoverable: boolean = rejV2 === 0 || rejV2 === 1 || rejV2 === 7;
    const delayMs: number = recoverable ? mod.eventsRetryDelayMs(500, 15000, attempt, 0) : 0;
    return {
      shouldRetry: recoverable,
      delayMs: Math.max(0, delayMs),
      attempt: attempt + 1,
      terminal: !recoverable
    };
  }

  public static biometricPolicyEvaluate(
    input: NativeBiometricPolicyInput
  ): NativeBiometricPolicyDecision {
    const rawIn: RawNapiBiometricPolicyInput = {
      hasSavedToken: input.hasSavedToken,
      biometricProtected: input.biometricProtected,
      deviceBiometricReady: input.deviceBiometricReady,
      lockedByUser: input.lockedByUser,
      exitedFromError: input.exitedFromError,
      rememberAccount: input.rememberAccount,
      enrollPromptDismissed: input.enrollPromptDismissed,
      isGuest: input.isGuest,
      isColdStart: input.isColdStart,
      biometricPromptActive: input.biometricPromptActive
    };
    const res: RawNapiBiometricPolicyDecision = BusinessNativeBridge
      .mod('biometricPolicyEvaluate')
      .biometricPolicyEvaluate(rawIn);
    return {
      loginMode: res.loginMode,
      logoutMode: res.logoutMode,
      shouldAutoPromptBiometric: res.shouldAutoPromptBiometric,
      shouldInvalidateBiometricBinding: res.shouldInvalidateBiometricBinding,
      shouldShowEnrollPrompt: res.shouldShowEnrollPrompt,
      showPasswordFormAndBiometricCardOnly: res.showPasswordFormAndBiometricCardOnly,
      shouldHideUnprotectedResume: res.shouldHideUnprotectedResume
    };
  }

  public static biometricPolicyOnLogoutChoice(
    biometricProtected: boolean,
    choice: number
  ): NativeBiometricLogoutEffect {
    const res: RawNapiBiometricLogoutEffect = BusinessNativeBridge
      .mod('biometricPolicyOnLogoutChoice')
      .biometricPolicyOnLogoutChoice(biometricProtected, choice);
    return {
      shouldRevokeServerToken: res.shouldRevokeServerToken,
      shouldClearSavedCredentials: res.shouldClearSavedCredentials,
      shouldClearBiometricBinding: res.shouldClearBiometricBinding,
      shouldSetLockedByUser: res.shouldSetLockedByUser,
      shouldStopEventStream: res.shouldStopEventStream,
      shouldUnbindPushToken: res.shouldUnbindPushToken
    };
  }

  public static biometricPolicyOnServerRejection(
    rejectionV2: number
  ): NativeBiometricLogoutEffect {
    const res: RawNapiBiometricLogoutEffect = BusinessNativeBridge
      .mod('biometricPolicyOnServerRejection')
      .biometricPolicyOnServerRejection(rejectionV2);
    return {
      shouldRevokeServerToken: res.shouldRevokeServerToken,
      shouldClearSavedCredentials: res.shouldClearSavedCredentials,
      shouldClearBiometricBinding: res.shouldClearBiometricBinding,
      shouldSetLockedByUser: res.shouldSetLockedByUser,
      shouldStopEventStream: res.shouldStopEventStream,
      shouldUnbindPushToken: res.shouldUnbindPushToken
    };
  }

  public static callInviteCreate(selfUserId: string): number {
    const ext: Object | null = BusinessNativeBridge.mod('callInviteCreate').callInviteCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('callInviteCreate', 'Native call invite coordinator was null.');
    }
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('callInviteSetAuthGeneration');
    mod.callInviteSetAuthGeneration(ext, 1);
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static callInviteDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('callInviteDestroy').callInviteDestroy(ext);
    }
  }

  public static callInviteReduceJson(
    handle: number,
    eventJson: string,
    nowMs: number,
    localInMeeting: boolean = false
  ): NativeCallInviteSnapshot {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteReduceJson', handle);
    const res: RawNapiCallInviteSnapshot = BusinessNativeBridge
      .mod('callInviteReduceJson')
      .callInviteReduceJson(ext, eventJson, nowMs, localInMeeting);
    return {
      stateJson: res.stateJson,
      activeCallId: res.activeCallId,
      phase: res.phase,
      changed: res.changed
    };
  }

  public static meetingCatalogCreate(): number {
    const ext: Object | null = BusinessNativeBridge.mod('catalogCreate').catalogCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('catalogCreate', 'Native catalog coordinator was null.');
    }
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static meetingCatalogDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('catalogDestroy').catalogDestroy(ext);
    }
  }

  public static meetingCatalogApplyJson(
    handle: number,
    payloadJson: string
  ): NativeMeetingCatalogResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogBeginUpcomingRefresh', handle);
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('catalogBeginUpcomingRefresh');
    const beginRes: RawNapiCatalogBeginResult = mod.catalogBeginUpcomingRefresh(ext, 1);
    const completeRes = mod.catalogCompleteUpcomingRefresh(ext, 1, beginRes.generation, true);
    let count: number = 0;
    try {
      const parsed = JSON.parse(payloadJson) as Record<string, Object>;
      const list = parsed['meetings'];
      if (Array.isArray(list)) {
        count = list.length;
      }
    } catch (_) {}
    return {
      catalogJson: payloadJson,
      count: count,
      changed: completeRes.commitSnapshot
    };
  }

  public static presenceWatchCreate(authGeneration: number = 1): number {
    const ext: Object | null = BusinessNativeBridge.mod('presenceCreate').presenceCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('presenceCreate', 'Native presence coordinator was null.');
    }
    BusinessNativeBridge.mod('presenceReset').presenceReset(ext, authGeneration);
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static presenceWatchDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('presenceDestroy').presenceDestroy(ext);
    }
  }

  public static presenceWatchApplyJson(
    handle: number,
    payloadJson: string
  ): NativePresenceWatchResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceSetFixedIds', handle);
    const ids: Array<string> = [];
    try {
      const parsed = JSON.parse(payloadJson) as Record<string, Object>;
      const rawIds = parsed['ids'];
      if (Array.isArray(rawIds)) {
        for (let i: number = 0; i < rawIds.length; i++) {
          ids.push(String(rawIds[i]));
        }
      }
    } catch (_) {}
    const plan = BusinessNativeBridge
      .mod('presenceSetFixedIds')
      .presenceSetFixedIds(ext, 1, ids, true);
    return {
      presenceJson: JSON.stringify(plan),
      changed: plan.shouldSend
    };
  }

  public static prejoinRunDeviceCheck(
    micAvailable: boolean,
    cameraAvailable: boolean,
    speakerAvailable: boolean,
    networkReachable: boolean
  ): NativeDeviceCheckResult {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('prejoinEvaluateDeviceCheck');
    const micSt: number = mod.prejoinEvaluateDeviceCheck(micAvailable ? 1 : 2, 0, true, micAvailable);
    const camSt: number = mod.prejoinEvaluateDeviceCheck(cameraAvailable ? 1 : 2, 0, true, cameraAvailable);
    const spkSt: number = mod.prejoinEvaluateDeviceCheck(speakerAvailable ? 1 : 2, 0, true, speakerAvailable);
    const netSt: number = mod.prejoinEvaluateDeviceCheck(networkReachable ? 1 : 2, 0, true, networkReachable);
    const passed: boolean = micSt === 1 && spkSt === 1 && netSt === 1;
    const summaryName: string = mod.prejoinDeviceCheckStatusName(passed ? 1 : 2);
    return {
      passed: passed,
      micReady: micSt === 1,
      cameraReady: camSt === 1,
      speakerReady: spkSt === 1,
      networkReady: netSt === 1,
      summary: summaryName
    };
  }

  public static prejoinExtractMinutesJson(transcriptJson: string, meetingTitle: string): string {
    const mod: CohavoraOhosNapiModule = BusinessNativeBridge.mod('minutesExtract');
    const lines: Array<RawNapiMinutesLine> = [];
    try {
      const arr = JSON.parse(transcriptJson) as Array<Record<string, Object>>;
      if (Array.isArray(arr)) {
        for (let i: number = 0; i < arr.length; i++) {
          const item = arr[i];
          const speaker: string = typeof item['speakerName'] === 'string'
            ? (item['speakerName'] as string)
            : (typeof item['speakerIdentity'] === 'string' ? (item['speakerIdentity'] as string) : 'Speaker');
          const text: string = typeof item['text'] === 'string' ? (item['text'] as string) : '';
          const isFinal: boolean = typeof item['isFinal'] === 'boolean' ? (item['isFinal'] as boolean) : true;
          lines.push({ speaker: speaker, text: text, finalCaption: isFinal, isCaption: true });
        }
      }
    } catch (_) {}

    const extRes: RawNapiMinutesExtractResult = mod.minutesExtract(lines, 5, 10);
    const decisions: Array<string> = [];
    const actions: Array<string> = [];
    const highlights: Array<string> = [];
    for (let i: number = 0; i < extRes.decisions.length; i++) {
      const idx: number = extRes.decisions[i];
      if (idx >= 0 && idx < lines.length) {
        decisions.push(`${lines[idx].speaker}: ${lines[idx].text}`);
      }
    }
    for (let i: number = 0; i < extRes.tasks.length; i++) {
      const idx: number = extRes.tasks[i];
      if (idx >= 0 && idx < lines.length) {
        actions.push(`${lines[idx].speaker}: ${lines[idx].text}`);
      }
    }
    for (let i: number = 0; i < extRes.highlights.length; i++) {
      const idx: number = extRes.highlights[i];
      if (idx >= 0 && idx < lines.length) {
        highlights.push(`${lines[idx].speaker}: ${lines[idx].text}`);
      }
    }
    return JSON.stringify({
      title: meetingTitle,
      summary: highlights.length > 0 ? highlights.join('\n') : '',
      decisions: decisions,
      actionItems: actions
    });
  }

  public static updateManifestVerifyAndCompare(
    manifestJson: string,
    publicKeyHex: string,
    currentVersionCode: number
  ): NativeUpdateManifestInfo {
    const pkBytes: Uint8Array | null = BusinessNativeBridge.decodeHexBytes(publicKeyHex);
    if (pkBytes === null || pkBytes.byteLength !== 32 || manifestJson.length === 0) {
      return {
        updateAvailable: false,
        forceUpdate: false,
        latestVersionName: '',
        latestVersionCode: 0,
        downloadUrl: '',
        sha256Hex: '',
        releaseNotes: '',
        signatureVerified: false
      };
    }
    const enc: util.TextEncoder = new util.TextEncoder();
    const rawBytes: Uint8Array = enc.encodeInto(manifestJson);
    const verified: NativeOhosVerifiedManifest | null = BusinessNativeBridge.updateAuthenticateOhosManifest(
      rawBytes,
      pkBytes,
      '',
      '',
      currentVersionCode,
      Math.floor(Date.now() / 1000),
      false
    );
    if (verified === null) {
      return {
        updateAvailable: false,
        forceUpdate: false,
        latestVersionName: '',
        latestVersionCode: 0,
        downloadUrl: '',
        sha256Hex: '',
        releaseNotes: '',
        signatureVerified: false
      };
    }
    return {
      updateAvailable: verified.updateAvailable,
      forceUpdate: verified.forceUpdate,
      latestVersionName: verified.versionName,
      latestVersionCode: verified.versionCode,
      downloadUrl: verified.urls.length > 0 ? verified.urls[0] : '',
      sha256Hex: verified.sha256Hex,
      releaseNotes: verified.releaseNotes,
      signatureVerified: true
    };
  }

  public static updateManifestAuthenticate(
    envelope: ArrayBuffer | Uint8Array,
    publicKey: ArrayBuffer | Uint8Array
  ): Uint8Array | null {
    return BusinessNativeBridge
      .mod('updateManifestAuthenticate')
      .updateManifestAuthenticate(envelope, publicKey);
  }

  public static updateAuthenticateOhosManifest(
    envelope: ArrayBuffer | Uint8Array,
    publicKey: ArrayBuffer | Uint8Array,
    expectedBundleName: string,
    preferredAbi: string,
    currentVersionCode: number,
    nowEpochSec: number,
    allowDebugHttp: boolean = false
  ): NativeOhosVerifiedManifest | null {
    const raw: RawNapiOhosVerifiedManifest | null = BusinessNativeBridge
      .mod('updateAuthenticateOhosManifest')
      .updateAuthenticateOhosManifest(
        envelope,
        publicKey,
        expectedBundleName,
        preferredAbi,
        currentVersionCode,
        nowEpochSec,
        allowDebugHttp
      );
    if (raw === null) {
      return null;
    }
    return {
      versionName: raw.versionName,
      versionCode: raw.versionCode,
      bundleName: raw.bundleName,
      abi: raw.abi,
      size: raw.size,
      sha256Hex: raw.sha256Hex,
      signerSha256: raw.signerSha256 ?? '',
      releaseNotes: raw.releaseNotes,
      forceUpdate: raw.forceUpdate,
      publishedAtSec: raw.publishedAtSec,
      expiresAtSec: raw.expiresAtSec,
      updateAvailable: raw.updateAvailable,
      urls: raw.urls.slice()
    };
  }

  public static async updateVerifyHapArchive(
    hapPath: string,
    expectedSize: number,
    expectedSha256Hex: string,
    expectedBundleName: string,
    expectedVersionName: string,
    expectedVersionCode: number,
    minInstalledVersionCode: number,
    expectedAbi: string,
    requireSigningBlock: boolean,
    expectedSignerSha256: string = ''
  ): Promise<NativeHapVerifyResult> {
    const raw: RawNapiHapVerifyResult = await BusinessNativeBridge
      .mod('updateVerifyHapArchive')
      .updateVerifyHapArchive(
        hapPath,
        expectedSize,
        expectedSha256Hex,
        expectedBundleName,
        expectedVersionName,
        expectedVersionCode,
        minInstalledVersionCode,
        expectedAbi,
        requireSigningBlock,
        expectedSignerSha256
      );
    return {
      ok: raw.ok,
      bundleName: raw.bundleName,
      versionCode: raw.versionCode,
      versionName: raw.versionName,
      errorMessage: raw.errorMessage
    };
  }

  public static annotationShouldProject(
    selectedOwner: string,
    selectedTrack: string,
    owner: string,
    track: string,
    previousRevision: number,
    revision: number,
    inVideo: boolean
  ): boolean {
    return BusinessNativeBridge
      .mod('annotationShouldProject')
      .annotationShouldProject(selectedOwner, selectedTrack, owner, track, previousRevision, revision, inVideo);
  }

  public static chatParseSha256HexStrict(hex: string): Uint8Array | null {
    return BusinessNativeBridge.mod('chatParseSha256HexStrict').chatParseSha256HexStrict(hex);
  }

  public static chatParsePacket(
    rawJson: string | ArrayBuffer | Uint8Array,
    localIdentity: string
  ): NativeChatParsedPacket | null {
    return BusinessNativeBridge.mod('chatParsePacket').chatParsePacket(rawJson, localIdentity);
  }

  public static chatBuildTextJson(
    messageId: string,
    text: string,
    seq: number,
    isPrivate: boolean,
    toIdentity: string = ''
  ): string {
    return BusinessNativeBridge
      .mod('chatBuildTextJson')
      .chatBuildTextJson(messageId, text, seq, isPrivate, toIdentity.length > 0 ? toIdentity : undefined);
  }

  public static chatBuildRecallJson(
    messageId: string,
    isPrivate: boolean,
    toIdentity: string = ''
  ): string {
    return BusinessNativeBridge
      .mod('chatBuildRecallJson')
      .chatBuildRecallJson(messageId, isPrivate, toIdentity.length > 0 ? toIdentity : undefined);
  }

  public static chatBuildMediaUnavailableJson(wireTransferId: string): string {
    return BusinessNativeBridge
      .mod('chatBuildMediaUnavailableJson')
      .chatBuildMediaUnavailableJson(wireTransferId);
  }

  public static chatBuildMediaResumeJson(wireTransferId: string, missingChunks: Array<number>): string {
    return BusinessNativeBridge
      .mod('chatBuildMediaResumeJson')
      .chatBuildMediaResumeJson(wireTransferId, missingChunks);
  }

  public static chatTextDedupCreate(): number {
    const ext: Object | null = BusinessNativeBridge.mod('chatTextDedupCreate').chatTextDedupCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('chatTextDedupCreate', 'Native chat text dedup was null.');
    }
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static chatTextDedupDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('chatTextDedupDestroy').chatTextDedupDestroy(ext);
    }
  }

  public static chatTextDedupClear(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('chatTextDedupClear', handle);
    BusinessNativeBridge.mod('chatTextDedupClear').chatTextDedupClear(ext);
  }

  public static chatTextDedupTryAdmit(
    handle: number,
    coordinatorSession: number,
    nativeRoomGeneration: number,
    participantIncarnation: number,
    encryptionRevision: number,
    roomSid: string,
    senderIdentity: string,
    wireMsgId: string,
    nowMs: number
  ): boolean {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('chatTextDedupTryAdmit', handle);
    return BusinessNativeBridge
      .mod('chatTextDedupTryAdmit')
      .chatTextDedupTryAdmit(
        ext,
        coordinatorSession,
        nativeRoomGeneration,
        participantIncarnation,
        encryptionRevision,
        roomSid,
        senderIdentity,
        wireMsgId,
        nowMs
      );
  }

  public static chatFormatRemoteUiId(
    senderIdentity: string,
    wireMsgId: string,
    seq: number,
    localCounter: number
  ): string {
    return BusinessNativeBridge
      .mod('chatFormatRemoteUiId')
      .chatFormatRemoteUiId(senderIdentity, wireMsgId, seq, localCounter);
  }

  public static chatCanRemoteRecall(
    actorIdentity: string,
    entryIsMine: boolean,
    entrySenderIdentity: string
  ): boolean {
    return BusinessNativeBridge
      .mod('chatCanRemoteRecall')
      .chatCanRemoteRecall(actorIdentity, entryIsMine, entrySenderIdentity);
  }

  public static attachmentAssemblerCreate(): number {
    const ext: Object = BusinessNativeBridge.mod('attachmentAssemblerCreate').attachmentAssemblerCreate();
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static attachmentAssemblerDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('attachmentAssemblerDestroy').attachmentAssemblerDestroy(ext);
    }
  }

  public static attachmentAssemblerActiveCount(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerActiveCount', handle);
    return BusinessNativeBridge.mod('attachmentAssemblerActiveCount').attachmentAssemblerActiveCount(ext);
  }

  public static attachmentAssemblerTerminalCount(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerTerminalCount', handle);
    return BusinessNativeBridge.mod('attachmentAssemblerTerminalCount').attachmentAssemblerTerminalCount(ext);
  }

  public static attachmentAssemblerSetDeferCommit(handle: number, defer: boolean): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerSetDeferCommit', handle);
    BusinessNativeBridge.mod('attachmentAssemblerSetDeferCommit').attachmentAssemblerSetDeferCommit(ext, defer);
  }

  public static attachmentAssemblerOnMediaPacketRaw(
    handle: number,
    coordinatorSession: number,
    encryptionRevision: number,
    senderKey: NativeParticipantIdentityKey,
    senderName: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerOnMediaPacketRaw', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerOnMediaPacketRaw')
      .attachmentAssemblerOnMediaPacketRaw(
        ext,
        coordinatorSession,
        encryptionRevision,
        senderKey,
        senderName,
        localIdentity,
        rawJson,
        nowMs
      );
  }

  public static attachmentAssemblerOnMediaUnavailable(
    handle: number,
    coordinatorSession: number,
    encryptionRevision: number,
    senderKey: NativeParticipantIdentityKey,
    wireTransferId: string,
    nowMs: number
  ): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerOnMediaUnavailable', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerOnMediaUnavailable')
      .attachmentAssemblerOnMediaUnavailable(
        ext,
        coordinatorSession,
        encryptionRevision,
        senderKey,
        wireTransferId,
        nowMs
      );
  }

  public static attachmentAssemblerCancelTransfer(
    handle: number,
    uiTransferId: string,
    nowMs: number
  ): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerCancelTransfer', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerCancelTransfer')
      .attachmentAssemblerCancelTransfer(ext, uiTransferId, nowMs);
  }

  public static attachmentAssemblerCancelParticipantTransfers(
    handle: number,
    senderKey: NativeParticipantIdentityKey,
    nowMs: number
  ): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerCancelParticipantTransfers', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerCancelParticipantTransfers')
      .attachmentAssemblerCancelParticipantTransfers(ext, senderKey, nowMs);
  }

  public static attachmentAssemblerOnEncryptionChanged(handle: number): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerOnEncryptionChanged', handle);
    return BusinessNativeBridge.mod('attachmentAssemblerOnEncryptionChanged').attachmentAssemblerOnEncryptionChanged(ext);
  }

  public static attachmentAssemblerClearAll(handle: number): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerClearAll', handle);
    return BusinessNativeBridge.mod('attachmentAssemblerClearAll').attachmentAssemblerClearAll(ext);
  }

  public static attachmentAssemblerRestoreParticipantTransfers(
    handle: number,
    oldKey: NativeParticipantIdentityKey,
    newKey: NativeParticipantIdentityKey,
    nowMs: number
  ): NativeAttachmentStepListResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerRestoreParticipantTransfers', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerRestoreParticipantTransfers')
      .attachmentAssemblerRestoreParticipantTransfers(ext, oldKey, newKey, nowMs);
  }

  public static attachmentAssemblerCommitCompletedTransfer(
    handle: number,
    key: NativeInboundTransferKey,
    nowMs: number
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerCommitCompletedTransfer', handle);
    BusinessNativeBridge
      .mod('attachmentAssemblerCommitCompletedTransfer')
      .attachmentAssemblerCommitCompletedTransfer(ext, key, nowMs);
  }

  public static attachmentAssemblerResetCompletionQueued(
    handle: number,
    key: NativeInboundTransferKey
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerResetCompletionQueued', handle);
    BusinessNativeBridge
      .mod('attachmentAssemblerResetCompletionQueued')
      .attachmentAssemblerResetCompletionQueued(ext, key);
  }

  public static attachmentAssemblerTickRecovery(
    handle: number,
    nowMs: number,
    force: boolean,
    participantIds: Array<string>,
    participantSids: Array<string>,
    validSenders: Array<string>,
    isActiveTransferFn?: (key: NativeInboundTransferKey, senderKey: NativeParticipantIdentityKey) => boolean
  ): NativeAttachmentRecoveryResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerTickRecovery', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerTickRecovery')
      .attachmentAssemblerTickRecovery(
        ext,
        nowMs,
        force,
        participantIds,
        participantSids,
        validSenders,
        isActiveTransferFn
      );
  }

  public static attachmentAssemblerFindActiveKeyByUiId(
    handle: number,
    uiTransferId: string
  ): NativeAttachmentFindKeyResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('attachmentAssemblerFindActiveKeyByUiId', handle);
    return BusinessNativeBridge
      .mod('attachmentAssemblerFindActiveKeyByUiId')
      .attachmentAssemblerFindActiveKeyByUiId(ext, uiTransferId);
  }

  public static outboundQueueCreate(): number {
    const ext: Object = BusinessNativeBridge.mod('outboundQueueCreate').outboundQueueCreate();
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static outboundQueueDestroy(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('outboundQueueDestroy').outboundQueueDestroy(ext);
    }
  }

  public static outboundQueueEmpty(handle: number): boolean {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueEmpty', handle);
    return BusinessNativeBridge.mod('outboundQueueEmpty').outboundQueueEmpty(ext);
  }

  public static outboundQueuePendingCount(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueuePendingCount', handle);
    return BusinessNativeBridge.mod('outboundQueuePendingCount').outboundQueuePendingCount(ext);
  }

  public static outboundQueueCacheCount(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueCacheCount', handle);
    return BusinessNativeBridge.mod('outboundQueueCacheCount').outboundQueueCacheCount(ext);
  }

  public static outboundQueueHasPendingPrimaryCommit(handle: number, transferId: string = ''): boolean {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueHasPendingPrimaryCommit', handle);
    return BusinessNativeBridge
      .mod('outboundQueueHasPendingPrimaryCommit')
      .outboundQueueHasPendingPrimaryCommit(ext, transferId);
  }

  public static outboundQueueClearPeerReplays(handle: number, peerIdentity: string): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueClearPeerReplays', handle);
    BusinessNativeBridge.mod('outboundQueueClearPeerReplays').outboundQueueClearPeerReplays(ext, peerIdentity);
  }

  public static outboundQueueEnqueue(
    handle: number,
    messageId: string,
    mediaType: string,
    fileName: string,
    data: ArrayBuffer | Uint8Array,
    seq: number,
    recipientIdentity: string,
    authorizedRecipients: Array<string>,
    nowMs: number
  ): NativeOutboundEnqueueResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueEnqueue', handle);
    return BusinessNativeBridge
      .mod('outboundQueueEnqueue')
      .outboundQueueEnqueue(
        ext,
        messageId,
        mediaType,
        fileName,
        data,
        seq,
        recipientIdentity,
        authorizedRecipients,
        nowMs
      );
  }

  public static outboundQueuePollNextPacket(
    handle: number,
    nowMs: number,
    bufferedBytes: number,
    peers: Array<string>
  ): NativeOutboundPollResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueuePollNextPacket', handle);
    return BusinessNativeBridge
      .mod('outboundQueuePollNextPacket')
      .outboundQueuePollNextPacket(ext, nowMs, bufferedBytes, peers);
  }

  public static outboundQueueMarkCurrentPacketSent(handle: number, nowMs: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueMarkCurrentPacketSent', handle);
    BusinessNativeBridge.mod('outboundQueueMarkCurrentPacketSent').outboundQueueMarkCurrentPacketSent(ext, nowMs);
  }

  public static outboundQueueHandleResumeRequestRaw(
    handle: number,
    senderIdentity: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): NativeOutboundResumeResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueHandleResumeRequestRaw', handle);
    return BusinessNativeBridge
      .mod('outboundQueueHandleResumeRequestRaw')
      .outboundQueueHandleResumeRequestRaw(ext, senderIdentity, localIdentity, rawJson, nowMs);
  }

  public static outboundQueueCancelById(handle: number, id: string): NativeOutboundCancelResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueCancelById', handle);
    return BusinessNativeBridge.mod('outboundQueueCancelById').outboundQueueCancelById(ext, id);
  }

  public static outboundQueueRecallByTransferId(handle: number, transferId: string): NativeOutboundCancelResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueRecallByTransferId', handle);
    return BusinessNativeBridge.mod('outboundQueueRecallByTransferId').outboundQueueRecallByTransferId(ext, transferId);
  }

  public static outboundQueueClearAll(handle: number): NativeOutboundCancelResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueueClearAll', handle);
    return BusinessNativeBridge.mod('outboundQueueClearAll').outboundQueueClearAll(ext);
  }

  public static outboundQueuePruneCache(handle: number, nowMs: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('outboundQueuePruneCache', handle);
    BusinessNativeBridge.mod('outboundQueuePruneCache').outboundQueuePruneCache(ext, nowMs);
  }

  public static sessionLifecycleReset(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleReset', handle);
    BusinessNativeBridge.mod('sessionLifecycleReset').sessionLifecycleReset(ext);
    const rec: SessionLifecycleRecord | undefined = BusinessNativeBridge.sessionRecords.get(handle);
    if (rec !== undefined) {
      rec.attempt = 0;
      rec.lastErrorCode = 0;
      rec.lastErrorMessage = '';
    }
  }

  public static sessionLifecycleBeginConfig(
    handle: number,
    config: NativeSessionStartConfig
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleBegin', handle);
    return BusinessNativeBridge.mod('sessionLifecycleBegin').sessionLifecycleBegin(ext, config);
  }

  public static sessionLifecycleOnRoomConnected(
    handle: number,
    sessionGeneration: number,
    nativeRoomGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnRoomConnected', handle);
    return BusinessNativeBridge
      .mod('sessionLifecycleOnRoomConnected')
      .sessionLifecycleOnRoomConnected(ext, sessionGeneration, nativeRoomGeneration);
  }

  public static sessionLifecycleOnConnectFailed(
    handle: number,
    sessionGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnConnectFailed', handle);
    return BusinessNativeBridge.mod('sessionLifecycleOnConnectFailed').sessionLifecycleOnConnectFailed(ext, sessionGeneration);
  }

  public static sessionLifecycleOnReconnecting(
    handle: number,
    sessionGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnReconnecting', handle);
    return BusinessNativeBridge.mod('sessionLifecycleOnReconnecting').sessionLifecycleOnReconnecting(ext, sessionGeneration);
  }

  public static sessionLifecycleOnReconnected(
    handle: number,
    sessionGeneration: number,
    nativeRoomGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnReconnected', handle);
    return BusinessNativeBridge
      .mod('sessionLifecycleOnReconnected')
      .sessionLifecycleOnReconnected(ext, sessionGeneration, nativeRoomGeneration);
  }

  public static sessionLifecycleOnBatchMediaPublished(
    handle: number,
    sessionGeneration: number,
    _nativeRoomGeneration: number = 0
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnBatchMediaPublished', handle);
    return BusinessNativeBridge
      .mod('sessionLifecycleOnBatchMediaPublished')
      .sessionLifecycleOnBatchMediaPublished(ext, sessionGeneration);
  }

  public static sessionLifecycleOnBatchMediaFailed(
    handle: number,
    sessionGeneration: number,
    nativeRoomGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnBatchMediaFailed', handle);
    return BusinessNativeBridge
      .mod('sessionLifecycleOnBatchMediaFailed')
      .sessionLifecycleOnBatchMediaFailed(ext, sessionGeneration, nativeRoomGeneration);
  }

  public static sessionLifecycleOnTrackStartupResult(
    handle: number,
    sessionGeneration: number,
    trackKind: number,
    state: number,
    fatal: boolean
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnTrackStartupResult', handle);
    return BusinessNativeBridge
      .mod('sessionLifecycleOnTrackStartupResult')
      .sessionLifecycleOnTrackStartupResult(ext, sessionGeneration, trackKind, state, fatal);
  }

  public static sessionLifecycleOnCancelOrLeave(
    handle: number,
    sessionGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnCancelOrLeave', handle);
    return BusinessNativeBridge.mod('sessionLifecycleOnCancelOrLeave').sessionLifecycleOnCancelOrLeave(ext, sessionGeneration);
  }

  public static sessionLifecycleOnDisconnected(
    handle: number,
    sessionGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleOnDisconnected', handle);
    return BusinessNativeBridge.mod('sessionLifecycleOnDisconnected').sessionLifecycleOnDisconnected(ext, sessionGeneration);
  }

  public static sessionLifecycleCompleteTeardown(
    handle: number,
    sessionGeneration: number
  ): RawNapiSessionTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('sessionLifecycleCompleteTeardown', handle);
    return BusinessNativeBridge.mod('sessionLifecycleCompleteTeardown').sessionLifecycleCompleteTeardown(ext, sessionGeneration);
  }

  public static mediaIntentCreateHandle(): number {
    const ext: Object | null = BusinessNativeBridge.mod('mediaIntentCreate').mediaIntentCreate();
    if (ext === null) {
      throw new CohavoraNativeAbiError('mediaIntentCreate', 'Native media intent was null.');
    }
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static mediaIntentDestroyHandle(handle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(handle);
    if (ext !== null) {
      BusinessNativeBridge.mod('mediaIntentDestroy').mediaIntentDestroy(ext);
    }
  }

  public static mediaIntentResetHandle(handle: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentReset', handle);
    BusinessNativeBridge.mod('mediaIntentReset').mediaIntentReset(ext);
  }

  public static mediaIntentSnapshotGet(handle: number): NativeMediaIntentSnapshot {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentSnapshotGet', handle);
    return BusinessNativeBridge.mod('mediaIntentSnapshotGet').mediaIntentSnapshotGet(ext).snapshot;
  }

  public static mediaIntentSnapshotGetV2(handle: number): NativeMediaIntentSnapshotV2 {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentSnapshotGetV2', handle);
    const result = BusinessNativeBridge.mod('mediaIntentSnapshotGetV2').mediaIntentSnapshotGetV2(ext);
    KernelNativeBridge.assertStatus('mediaIntentSnapshotGetV2', result.status);
    if (result.snapshot.version !== 2) {
      throw new CohavoraNativeAbiError('mediaIntentSnapshotGetV2', 'Unsupported media intent snapshot version.');
    }
    return result.snapshot;
  }

  public static mediaIntentMarkPrepState(
    handle: number, sessionGeneration: bigint, isVideo: boolean, state: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentMarkPrepState', handle);
    return BusinessNativeBridge.mod('mediaIntentMarkPrepState')
      .mediaIntentMarkPrepState(ext, sessionGeneration, isVideo, state);
  }

  public static mediaIntentOnMuteApplied(
    handle: number, sessionGeneration: bigint, isVideo: boolean, revision: bigint
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnMuteApplied', handle);
    return BusinessNativeBridge.mod('mediaIntentOnMuteApplied')
      .mediaIntentOnMuteApplied(ext, sessionGeneration, isVideo, revision);
  }

  public static mediaIntentBeginSession(
    handle: number,
    sessionGeneration: number | bigint,
    reconnectPolicy: number,
    micDesired: boolean,
    camDesired: boolean,
    preferredCameraId: string
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentBeginSession', handle);
    return BusinessNativeBridge
      .mod('mediaIntentBeginSession')
      .mediaIntentBeginSession(ext, sessionGeneration, reconnectPolicy, micDesired, camDesired, preferredCameraId);
  }

  public static mediaIntentSetUserMicDesired(
    handle: number,
    sessionGeneration: number,
    desired: boolean
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentSetUserMicDesired', handle);
    return BusinessNativeBridge
      .mod('mediaIntentSetUserMicDesired')
      .mediaIntentSetUserMicDesired(ext, sessionGeneration, desired);
  }

  public static mediaIntentSetUserCamDesired(
    handle: number,
    sessionGeneration: number,
    desired: boolean,
    hasPreferredCamera: boolean,
    preferredCameraId: string
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentSetUserCamDesired', handle);
    return BusinessNativeBridge
      .mod('mediaIntentSetUserCamDesired')
      .mediaIntentSetUserCamDesired(ext, sessionGeneration, desired, hasPreferredCamera, preferredCameraId);
  }

  public static mediaIntentOnPermissionDenied(
    handle: number,
    sessionGeneration: number,
    isVideo: boolean
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnPermissionDenied', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnPermissionDenied')
      .mediaIntentOnPermissionDenied(ext, sessionGeneration, isVideo);
  }

  public static mediaIntentOnSystemInterrupt(
    handle: number,
    sessionGeneration: number,
    reasons: number,
    pauseShare: boolean
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnSystemInterrupt', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnSystemInterrupt')
      .mediaIntentOnSystemInterrupt(ext, sessionGeneration, reasons, pauseShare);
  }

  public static mediaIntentOnSystemResume(
    handle: number,
    sessionGeneration: number,
    reasons: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnSystemResume', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnSystemResume')
      .mediaIntentOnSystemResume(ext, sessionGeneration, reasons);
  }

  public static mediaIntentOnCameraDevicesChanged(
    handle: number,
    sessionGeneration: number,
    cameras: Array<string>,
    activeCameraId: string
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnCameraDevicesChanged', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnCameraDevicesChanged')
      .mediaIntentOnCameraDevicesChanged(ext, sessionGeneration, cameras, activeCameraId);
  }

  public static mediaIntentOnShareStarted(
    handle: number,
    sessionGeneration: number,
    quality: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnShareStarted', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnShareStarted')
      .mediaIntentOnShareStarted(ext, sessionGeneration, quality);
  }

  public static mediaIntentSetUserSharePaused(
    handle: number,
    sessionGeneration: number,
    paused: boolean
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentSetUserSharePaused', handle);
    return BusinessNativeBridge
      .mod('mediaIntentSetUserSharePaused')
      .mediaIntentSetUserSharePaused(ext, sessionGeneration, paused);
  }

  public static mediaIntentRequestShareQuality(
    handle: number,
    sessionGeneration: number,
    quality: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentRequestShareQuality', handle);
    return BusinessNativeBridge
      .mod('mediaIntentRequestShareQuality')
      .mediaIntentRequestShareQuality(ext, sessionGeneration, quality);
  }

  public static mediaIntentOnShareQualityResult(
    handle: number,
    sessionGeneration: number,
    revision: number,
    appliedQuality: number,
    qualityStatus: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnShareQualityResult', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnShareQualityResult')
      .mediaIntentOnShareQualityResult(ext, sessionGeneration, revision, appliedQuality, qualityStatus);
  }

  public static mediaIntentOnShareStopped(
    handle: number,
    sessionGeneration: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnShareStopped', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnShareStopped')
      .mediaIntentOnShareStopped(ext, sessionGeneration);
  }

  public static mediaIntentOnReconnectStarted(
    handle: number,
    sessionGeneration: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnReconnectStarted', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnReconnectStarted')
      .mediaIntentOnReconnectStarted(ext, sessionGeneration);
  }

  public static mediaIntentOnReconnectCompleted(
    handle: number,
    sessionGeneration: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentOnReconnectCompleted', handle);
    return BusinessNativeBridge
      .mod('mediaIntentOnReconnectCompleted')
      .mediaIntentOnReconnectCompleted(ext, sessionGeneration);
  }

  public static mediaIntentEndSession(
    handle: number,
    sessionGeneration: number
  ): NativeMediaIntentTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('mediaIntentEndSession', handle);
    return BusinessNativeBridge
      .mod('mediaIntentEndSession')
      .mediaIntentEndSession(ext, sessionGeneration);
  }

  public static callInviteSetAuthGeneration(
    handle: number,
    authGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteSetAuthGeneration', handle);
    return BusinessNativeBridge
      .mod('callInviteSetAuthGeneration')
      .callInviteSetAuthGeneration(ext, authGeneration) as NativeCallTransitionResult;
  }

  public static callInvitePhase(handle: number): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInvitePhase', handle);
    return BusinessNativeBridge.mod('callInvitePhase').callInvitePhase(ext);
  }

  public static callInviteBeginOutgoing(
    handle: number,
    authGeneration: number,
    callerUserId: string,
    calleeUserId: string,
    inMeeting: boolean
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteBeginOutgoing', handle);
    return BusinessNativeBridge
      .mod('callInviteBeginOutgoing')
      .callInviteBeginOutgoing(ext, authGeneration, callerUserId, calleeUserId, inMeeting) as NativeCallTransitionResult;
  }

  public static callInviteOnOutgoingStarted(
    handle: number,
    authGeneration: number,
    callGeneration: number,
    ok: boolean,
    meta: NativeCallSessionMeta | null,
    nowMs: number,
    errorMessage: string
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteOnOutgoingStarted', handle);
    return BusinessNativeBridge
      .mod('callInviteOnOutgoingStarted')
      .callInviteOnOutgoingStarted(
        ext,
        authGeneration,
        callGeneration,
        ok,
        meta,
        nowMs,
        errorMessage
      ) as NativeCallTransitionResult;
  }

  public static callInviteBeginCancelOutgoing(
    handle: number,
    authGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteBeginCancelOutgoing', handle);
    return BusinessNativeBridge
      .mod('callInviteBeginCancelOutgoing')
      .callInviteBeginCancelOutgoing(ext, authGeneration) as NativeCallTransitionResult;
  }

  public static callInviteOnCancelOutgoingFinished(
    handle: number,
    authGeneration: number,
    callGeneration: number,
    ok: boolean,
    errorMessage: string
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteOnCancelOutgoingFinished', handle);
    return BusinessNativeBridge
      .mod('callInviteOnCancelOutgoingFinished')
      .callInviteOnCancelOutgoingFinished(
        ext,
        authGeneration,
        callGeneration,
        ok,
        errorMessage
      ) as NativeCallTransitionResult;
  }

  public static callInviteOnOutgoingTimeout(
    handle: number,
    authGeneration: number,
    callGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteOnOutgoingTimeout', handle);
    return BusinessNativeBridge
      .mod('callInviteOnOutgoingTimeout')
      .callInviteOnOutgoingTimeout(ext, authGeneration, callGeneration) as NativeCallTransitionResult;
  }

  public static callInviteBeginAcceptIncoming(
    handle: number,
    authGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteBeginAcceptIncoming', handle);
    return BusinessNativeBridge
      .mod('callInviteBeginAcceptIncoming')
      .callInviteBeginAcceptIncoming(ext, authGeneration) as NativeCallTransitionResult;
  }

  public static callInviteOnIncomingAccepted(
    handle: number,
    authGeneration: number,
    callGeneration: number,
    ok: boolean,
    meta: NativeCallSessionMeta | null,
    livekit: NativeCallLiveKitMeta | null,
    errorMessage: string
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteOnIncomingAccepted', handle);
    return BusinessNativeBridge
      .mod('callInviteOnIncomingAccepted')
      .callInviteOnIncomingAccepted(
        ext,
        authGeneration,
        callGeneration,
        ok,
        meta,
        livekit,
        errorMessage
      ) as NativeCallTransitionResult;
  }

  public static callInviteRejectIncoming(
    handle: number,
    authGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteRejectIncoming', handle);
    return BusinessNativeBridge
      .mod('callInviteRejectIncoming')
      .callInviteRejectIncoming(ext, authGeneration) as NativeCallTransitionResult;
  }

  public static callInviteOnIncomingTimeout(
    handle: number,
    authGeneration: number,
    callGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteOnIncomingTimeout', handle);
    return BusinessNativeBridge
      .mod('callInviteOnIncomingTimeout')
      .callInviteOnIncomingTimeout(ext, authGeneration, callGeneration) as NativeCallTransitionResult;
  }

  public static callInviteApplyStreamEventEx(
    handle: number,
    authGeneration: number,
    kind: number,
    meta: NativeCallSessionMeta | null,
    livekit: NativeCallLiveKitMeta | null,
    nowMs: number,
    inMeeting: boolean
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteApplyStreamEvent', handle);
    return BusinessNativeBridge
      .mod('callInviteApplyStreamEvent')
      .callInviteApplyStreamEvent(
        ext,
        authGeneration,
        kind,
        meta,
        livekit,
        nowMs,
        inMeeting
      ) as NativeCallTransitionResult;
  }

  public static callInviteCompleteMeetingHandoff(
    handle: number,
    authGeneration: number,
    callGeneration: number
  ): NativeCallTransitionResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('callInviteCompleteMeetingHandoff', handle);
    return BusinessNativeBridge
      .mod('callInviteCompleteMeetingHandoff')
      .callInviteCompleteMeetingHandoff(ext, authGeneration, callGeneration) as NativeCallTransitionResult;
  }

  public static catalogNormalizeMeetingId(rawMeetingId: string): string {
    return BusinessNativeBridge.mod('catalogNormalizeMeetingId').catalogNormalizeMeetingId(rawMeetingId);
  }

  public static catalogMatchesActiveMeeting(
    activeId: string,
    activeCode: string,
    idA: string,
    codeA: string,
    idB: string,
    codeB: string
  ): boolean {
    return BusinessNativeBridge
      .mod('catalogMatchesActiveMeeting')
      .catalogMatchesActiveMeeting(activeId, activeCode, idA, codeA, idB, codeB);
  }

  public static catalogResetForAuthGeneration(handle: number, authGeneration: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogResetForAuthGeneration', handle);
    BusinessNativeBridge.mod('catalogResetForAuthGeneration').catalogResetForAuthGeneration(ext, authGeneration);
  }

  public static catalogBeginUpcomingRefresh(handle: number, authGeneration: number): NativeCatalogBeginResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogBeginUpcomingRefresh', handle);
    return BusinessNativeBridge.mod('catalogBeginUpcomingRefresh').catalogBeginUpcomingRefresh(ext, authGeneration);
  }

  public static catalogCompleteUpcomingRefresh(
    handle: number,
    authGeneration: number,
    listGeneration: number,
    ok: boolean
  ): NativeCatalogCompleteResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogCompleteUpcomingRefresh', handle);
    return BusinessNativeBridge
      .mod('catalogCompleteUpcomingRefresh')
      .catalogCompleteUpcomingRefresh(ext, authGeneration, listGeneration, ok);
  }

  public static catalogBeginHistoryRefresh(handle: number, authGeneration: number): NativeCatalogBeginResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogBeginHistoryRefresh', handle);
    return BusinessNativeBridge.mod('catalogBeginHistoryRefresh').catalogBeginHistoryRefresh(ext, authGeneration);
  }

  public static catalogCompleteHistoryRefresh(
    handle: number,
    authGeneration: number,
    listGeneration: number,
    ok: boolean
  ): NativeCatalogCompleteResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogCompleteHistoryRefresh', handle);
    return BusinessNativeBridge
      .mod('catalogCompleteHistoryRefresh')
      .catalogCompleteHistoryRefresh(ext, authGeneration, listGeneration, ok);
  }

  public static catalogBeginDetailRefresh(
    handle: number,
    authGeneration: number,
    meetingId: string
  ): NativeCatalogBeginResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogBeginDetailRefresh', handle);
    return BusinessNativeBridge
      .mod('catalogBeginDetailRefresh')
      .catalogBeginDetailRefresh(ext, authGeneration, meetingId);
  }

  public static catalogCompleteDetailRefresh(
    handle: number,
    authGeneration: number,
    meetingId: string,
    detailGeneration: number,
    ok: boolean
  ): NativeCatalogCompleteResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogCompleteDetailRefresh', handle);
    return BusinessNativeBridge
      .mod('catalogCompleteDetailRefresh')
      .catalogCompleteDetailRefresh(ext, authGeneration, meetingId, detailGeneration, ok);
  }

  public static catalogBeginWrite(handle: number, authGeneration: number): NativeCatalogWriteBeginResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogBeginWrite', handle);
    return BusinessNativeBridge.mod('catalogBeginWrite').catalogBeginWrite(ext, authGeneration);
  }

  public static catalogCompleteWrite(
    handle: number,
    authGeneration: number,
    writeId: number,
    ok: boolean,
    alsoRefreshHistory: boolean
  ): NativeCatalogWriteCompleteResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogCompleteWrite', handle);
    return BusinessNativeBridge
      .mod('catalogCompleteWrite')
      .catalogCompleteWrite(ext, authGeneration, writeId, ok, alsoRefreshHistory);
  }

  public static catalogSetActiveMeeting(
    handle: number,
    authGeneration: number,
    meetingId: string,
    meetingCode: string
  ): boolean {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogSetActiveMeeting', handle);
    return BusinessNativeBridge
      .mod('catalogSetActiveMeeting')
      .catalogSetActiveMeeting(ext, authGeneration, meetingId, meetingCode);
  }

  public static catalogGetActiveMeeting(handle: number): NativeCatalogActiveMeetingResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('catalogGetActiveMeeting', handle);
    return BusinessNativeBridge.mod('catalogGetActiveMeeting').catalogGetActiveMeeting(ext);
  }

  public static presenceReset(handle: number, authGeneration: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceReset', handle);
    BusinessNativeBridge.mod('presenceReset').presenceReset(ext, authGeneration);
  }

  public static presenceSetFixedIds(
    handle: number,
    authGeneration: number,
    ids: Array<string>,
    connected: boolean
  ): NativePresencePlanResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceSetFixedIds', handle);
    return BusinessNativeBridge
      .mod('presenceSetFixedIds')
      .presenceSetFixedIds(ext, authGeneration, ids, connected);
  }

  public static presenceSetViewportIds(
    handle: number,
    authGeneration: number,
    sourceKind: number,
    ids: Array<string>,
    nowMs: number = Date.now()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceSetViewportIds', handle);
    return BusinessNativeBridge
      .mod('presenceSetViewportIds')
      .presenceSetViewportIds(ext, authGeneration, sourceKind, ids, nowMs);
  }

  public static presenceClearViewportSource(
    handle: number,
    authGeneration: number,
    sourceKind: number,
    nowMs: number = Date.now()
  ): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceClearViewportSource', handle);
    return BusinessNativeBridge
      .mod('presenceClearViewportSource')
      .presenceClearViewportSource(ext, authGeneration, sourceKind, nowMs);
  }

  public static presenceNextDueDelayMs(handle: number, nowMs: number = Date.now()): number {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceNextDueDelayMs', handle);
    return BusinessNativeBridge.mod('presenceNextDueDelayMs').presenceNextDueDelayMs(ext, nowMs);
  }

  public static presenceFlushIfDue(
    handle: number,
    authGeneration: number,
    nowMs: number,
    connected: boolean,
    force: boolean
  ): NativePresencePlanResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceFlushIfDue', handle);
    return BusinessNativeBridge
      .mod('presenceFlushIfDue')
      .presenceFlushIfDue(ext, authGeneration, nowMs, connected, force);
  }

  public static presenceOnStreamConnected(handle: number, authGeneration: number): NativePresencePlanResult {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceOnStreamConnected', handle);
    return BusinessNativeBridge.mod('presenceOnStreamConnected').presenceOnStreamConnected(ext, authGeneration);
  }

  public static presenceOnStreamDisconnected(handle: number, authGeneration: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('presenceOnStreamDisconnected', handle);
    BusinessNativeBridge.mod('presenceOnStreamDisconnected').presenceOnStreamDisconnected(ext, authGeneration);
  }

  public static accountEvaluateSavedSession(
    biometricEnabled: boolean,
    hasToken: boolean,
    autoLogin: boolean,
    allowedAfterLogout: boolean
  ): number {
    return BusinessNativeBridge
      .mod('accountEvaluateSavedSession')
      .accountEvaluateSavedSession(biometricEnabled, hasToken, autoLogin, allowedAfterLogout);
  }

  public static readonly PASSWORD_UPDATE_OK: number = 0;
  public static readonly PASSWORD_UPDATE_CURRENT_REQUIRED: number = 1;
  public static readonly PASSWORD_UPDATE_NEW_LENGTH: number = 2;
  public static readonly PASSWORD_UPDATE_CONFIRM_MISMATCH: number = 3;
  public static readonly PASSWORD_UPDATE_SAME_AS_CURRENT: number = 4;

  public static accountValidatePasswordUpdate(
    currentPassword: string,
    newPassword: string,
    confirmPassword: string
  ): number {
    return BusinessNativeBridge
      .mod('accountValidatePasswordUpdate')
      .accountValidatePasswordUpdate(currentPassword, newPassword, confirmPassword);
  }

  public static authCanRetryWithoutResponse(path: string): boolean {
    return BusinessNativeBridge.mod('authCanRetryWithoutResponse').authCanRetryWithoutResponse(path);
  }

  public static authClassifyCredentialRejection(statusCode: number): number {
    return BusinessNativeBridge.mod('authClassifyCredentialRejection').authClassifyCredentialRejection(statusCode);
  }

  public static authClassifyRejectionV2(httpStatus: number, businessCode: number, reason: string): number {
    return BusinessNativeBridge
      .mod('authClassifyRejectionV2')
      .authClassifyRejectionV2(httpStatus, businessCode, reason);
  }

  public static authCanReplayAfterRefresh(path: string): boolean {
    return BusinessNativeBridge.mod('authCanReplayAfterRefresh').authCanReplayAfterRefresh(path);
  }

  public static authNextProactiveRefreshDelayMs(
    clientNowMs: number,
    serverClockOffsetMs: number,
    accessIssuedAtMs: number,
    accessExpiresAtMs: number,
    jitterPermille: number
  ): number {
    return BusinessNativeBridge
      .mod('authNextProactiveRefreshDelayMs')
      .authNextProactiveRefreshDelayMs(
        clientNowMs,
        serverClockOffsetMs,
        accessIssuedAtMs,
        accessExpiresAtMs,
        jitterPermille
      );
  }

  public static authDecideRecoveryAction(
    rejectionV2: number,
    refreshTransportFailed: boolean,
    hasRefreshToken: boolean
  ): number {
    return BusinessNativeBridge
      .mod('authDecideRecoveryAction')
      .authDecideRecoveryAction(rejectionV2, refreshTransportFailed, hasRefreshToken);
  }

  public static endpointEvaluate(rawUrl: string, debugHttp: boolean): NativeEndpointEvaluateResult {
    const raw: RawNapiEndpointEvaluateResult = BusinessNativeBridge
      .mod('endpointEvaluate')
      .endpointEvaluate(rawUrl, debugHttp);
    return {
      status: raw.status,
      canonicalUrl: raw.canonicalUrl
    };
  }

  public static endpointIsSameOrigin(baseUrl: string, targetUrl: string): boolean {
    return BusinessNativeBridge.mod('endpointIsSameOrigin').endpointIsSameOrigin(baseUrl, targetUrl);
  }

  public static endpointBuildWsUrl(baseUrl: string, sinceSeq: number): string {
    return BusinessNativeBridge.mod('endpointBuildWsUrl').endpointBuildWsUrl(baseUrl, sinceSeq);
  }

  public static redactUrl(rawUrl: string): string {
    return BusinessNativeBridge.mod('redactUrl').redactUrl(rawUrl);
  }

  public static redactLogText(rawText: string): string {
    return BusinessNativeBridge.mod('redactLogText').redactLogText(rawText);
  }

  public static omClassifyError(
    failureLayer: number,
    clientCode: number,
    businessCode: number,
    rawMessage: string,
    forceTokenExpired: boolean
  ): number {
    return BusinessNativeBridge
      .mod('omClassifyError')
      .omClassifyError(failureLayer, clientCode, businessCode, rawMessage, forceTokenExpired);
  }

  public static annotationPacketEncodeJson(inputJson: string): string {
    return BusinessNativeBridge.mod('annotationPacketEncodeJson').annotationPacketEncodeJson(inputJson);
  }

  public static annotationPacketDecodeJson(
    senderIdentity: string,
    rawJson: string
  ): string {
    return BusinessNativeBridge
      .mod('annotationPacketDecodeJson')
      .annotationPacketDecodeJson(senderIdentity, rawJson);
  }

  public static moderationEncodeJson(
    command: number,
    senderIdentity: string,
    targetIdentity: string,
    valueBool: boolean,
    timestampMs: number
  ): string {
    return BusinessNativeBridge
      .mod('moderationEncodeJson')
      .moderationEncodeJson(command, senderIdentity, targetIdentity, valueBool, timestampMs);
  }

  public static moderationDecodeJson(rawJson: string, fallbackTimestampMs: number): string {
    return BusinessNativeBridge
      .mod('moderationDecodeJson')
      .moderationDecodeJson(rawJson, fallbackTimestampMs);
  }

  public static moderationEncodeStreamOperate(
    operatorUserId: string,
    targetUserIds: Array<string>,
    hasCamera: boolean,
    cameraOn: boolean,
    hasMic: boolean,
    micOn: boolean
  ): ArrayBuffer {
    return BusinessNativeBridge
      .mod('moderationEncodeStreamOperate')
      .moderationEncodeStreamOperate(operatorUserId, targetUserIds, hasCamera, cameraOn, hasMic, micOn);
  }

  public static moderationDecodeStreamOperateLocal(
    payload: ArrayBuffer | Uint8Array,
    localUserId: string
  ): string {
    return BusinessNativeBridge
      .mod('moderationDecodeStreamOperateLocal')
      .moderationDecodeStreamOperateLocal(payload, localUserId);
  }

  public static moderationEncodeHandJson(raised: boolean): string {
    return BusinessNativeBridge
      .mod('moderationEncodeHandJson')
      .moderationEncodeHandJson(raised);
  }

  public static moderationDecodeHandJson(rawJson: string): number {
    return BusinessNativeBridge
      .mod('moderationDecodeHandJson')
      .moderationDecodeHandJson(rawJson);
  }

  public static moderationParseRoomAuthorityJson(rawMetadataJson: string): string {
    return BusinessNativeBridge
      .mod('moderationParseRoomAuthorityJson')
      .moderationParseRoomAuthorityJson(rawMetadataJson);
  }

  public static moderationAuthorizeAction(
    originIsServer: boolean,
    senderIdentity: string,
    claimedOperatorId: string,
    targetIdentity: string,
    effectiveHostId: string,
    coHostIds: Array<string>,
    actionKind: number
  ): boolean {
    return BusinessNativeBridge
      .mod('moderationAuthorizeAction')
      .moderationAuthorizeAction(
        originIsServer,
        senderIdentity,
        claimedOperatorId,
        targetIdentity,
        effectiveHostId,
        coHostIds,
        actionKind
      );
  }

  public static moderationDecodeNotifyJson(
    payload: ArrayBuffer | Uint8Array,
    localUserId: string
  ): string {
    return BusinessNativeBridge
      .mod('moderationDecodeNotifyJson')
      .moderationDecodeNotifyJson(payload, localUserId);
  }

  public static moderationClassifyDisconnectJson(
    rawReasonCode: number,
    rawMessage: string
  ): string {
    return BusinessNativeBridge
      .mod('moderationClassifyDisconnectJson')
      .moderationClassifyDisconnectJson(rawReasonCode, rawMessage);
  }

  public static moderationClassifyDisconnect(
    rawReasonCode: number,
    rawMessage: string
  ): NativeDisconnectClassification | null {
    const raw: string = BusinessNativeBridge.moderationClassifyDisconnectJson(rawReasonCode, rawMessage);
    if (raw.length === 0) {
      return null;
    }
    try {
      const parsed: Record<string, Object> = JSON.parse(raw) as Record<string, Object>;
      const kind: string = typeof parsed['kind'] === 'string' ? (parsed['kind'] as string) : '';
      if (kind.length === 0) {
        return null;
      }
      return {
        kind: kind,
        kindCode: typeof parsed['kindCode'] === 'number' ? (parsed['kindCode'] as number) : 0,
        reasonCode: typeof parsed['reasonCode'] === 'string' ? (parsed['reasonCode'] as string) : 'UNKNOWN',
        shouldNotifyUser: typeof parsed['shouldNotifyUser'] === 'boolean' ? (parsed['shouldNotifyUser'] as boolean) : true,
        shouldSendBestEffortLeave: typeof parsed['shouldSendBestEffortLeave'] === 'boolean'
          ? (parsed['shouldSendBestEffortLeave'] as boolean)
          : true
      };
    } catch (_err) {
      return null;
    }
  }

  public static transcriptCreate(maxEntries: number): Object {
    return BusinessNativeBridge
      .mod('transcriptAggregatorCreate')
      .transcriptAggregatorCreate(maxEntries);
  }

  public static transcriptDestroy(handle: Object): void {
    BusinessNativeBridge.mod('transcriptAggregatorDestroy').transcriptAggregatorDestroy(handle);
  }

  public static transcriptClear(handle: Object): void {
    BusinessNativeBridge.mod('transcriptAggregatorClear').transcriptAggregatorClear(handle);
  }

  public static transcriptIngestNative(
    handle: Object,
    speakerIdentity: string,
    segmentId: string,
    text: string,
    sourceText: string,
    sourceLanguage: string,
    language: string,
    trackSid: string,
    timestampMs: number,
    endTimeMs: number,
    isFinal: boolean,
    isTranslated: boolean,
    isLocalSpeaker: boolean,
    isAgentGenerated: boolean,
    resolvedSpeakerName: string
  ): boolean {
    return BusinessNativeBridge
      .mod('transcriptAggregatorIngestNative')
      .transcriptAggregatorIngestNative(
        handle,
        speakerIdentity,
        segmentId,
        text,
        sourceText,
        sourceLanguage,
        language,
        trackSid,
        timestampMs,
        endTimeMs,
        isFinal,
        isTranslated,
        isLocalSpeaker,
        isAgentGenerated,
        resolvedSpeakerName
      );
  }

  public static transcriptEntriesJson(handle: Object): string {
    return BusinessNativeBridge
      .mod('transcriptAggregatorEntriesJson')
      .transcriptAggregatorEntriesJson(handle);
  }

  public static readonly UI_PLATFORM_DESKTOP: number = 0;
  public static readonly UI_PLATFORM_ANDROID: number = 1;
  public static readonly UI_PLATFORM_HARMONYOS: number = 2;

  public static buildUiNavigationGuide(
    platform: number,
    labelsJson: string,
    showConsoleButton: boolean = false
  ): string {
    return BusinessNativeBridge
      .mod('buildUiNavigationGuide')
      .buildUiNavigationGuide(platform, labelsJson, showConsoleButton);
  }

  public static buildClientPreferencesUiDetails(
    platform: number,
    rawPrefsJson: string,
    labelsJson: string
  ): string {
    return BusinessNativeBridge
      .mod('buildClientPreferencesUiDetails')
      .buildClientPreferencesUiDetails(platform, rawPrefsJson, labelsJson);
  }

  public static followupBuildSystemPrompt(): string {
    return BusinessNativeBridge.mod('followupBuildSystemPrompt').followupBuildSystemPrompt();
  }

  public static followupFilterCreate(): Object | null {
    return BusinessNativeBridge.mod('followupFilterCreate').followupFilterCreate();
  }

  public static followupFilterDestroy(handle: Object): void {
    BusinessNativeBridge.mod('followupFilterDestroy').followupFilterDestroy(handle);
  }

  public static followupFilterReset(handle: Object): void {
    BusinessNativeBridge.mod('followupFilterReset').followupFilterReset(handle);
  }

  public static followupFilterFeed(handle: Object, utf8Delta: string): string {
    return BusinessNativeBridge.mod('followupFilterFeed').followupFilterFeed(handle, utf8Delta);
  }

  public static followupFilterFlushJson(handle: Object): string {
    return BusinessNativeBridge.mod('followupFilterFlushJson').followupFilterFlushJson(handle);
  }

  public static followupEngineCreate(): Object | null {
    return BusinessNativeBridge.mod('followupEngineCreate').followupEngineCreate();
  }

  public static followupEngineDestroy(handle: Object): void {
    BusinessNativeBridge.mod('followupEngineDestroy').followupEngineDestroy(handle);
  }

  public static followupEngineClear(handle: Object): void {
    BusinessNativeBridge.mod('followupEngineClear').followupEngineClear(handle);
  }

  public static followupEngineRecordTool(
    handle: Object,
    turnGen: number,
    toolId: string,
    argsJson: string,
    resultJson: string
  ): void {
    BusinessNativeBridge.mod('followupEngineRecordTool').followupEngineRecordTool(
      handle, turnGen, toolId, argsJson, resultJson);
  }

  public static followupEngineEvaluateJson(
    handle: Object,
    evalReqJson: string,
    platform: number,
    inMeeting: boolean,
    allowInMeetingTools: boolean,
    writesEnabled: boolean,
    isHost: boolean,
    accountDirAllowed: boolean,
    clientPrefsAllowed: boolean,
    encryptedMeeting: boolean,
    e2eeAuthorized: boolean
  ): string {
    return BusinessNativeBridge.mod('followupEngineEvaluateJson').followupEngineEvaluateJson(
      handle, evalReqJson, platform, inMeeting, allowInMeetingTools, writesEnabled,
      isHost, accountDirAllowed, clientPrefsAllowed, encryptedMeeting, e2eeAuthorized);
  }

  public static followupEngineRecordEvent(handle: Object, itemId: string, eventKind: number): void {
    BusinessNativeBridge.mod('followupEngineRecordEvent').followupEngineRecordEvent(
      handle, itemId, eventKind);
  }

  public static followupEngineValidateClick(
    handle: Object,
    clickReqJson: string,
    platform: number,
    inMeeting: boolean,
    allowInMeetingTools: boolean,
    writesEnabled: boolean,
    isHost: boolean,
    accountDirAllowed: boolean,
    clientPrefsAllowed: boolean,
    encryptedMeeting: boolean,
    e2eeAuthorized: boolean
  ): boolean {
    return BusinessNativeBridge.mod('followupEngineValidateClick').followupEngineValidateClick(
      handle, clickReqJson, platform, inMeeting, allowInMeetingTools, writesEnabled,
      isHost, accountDirAllowed, clientPrefsAllowed, encryptedMeeting, e2eeAuthorized);
  }

  public static workspaceModeFromString(modeStr: string): number {
    return BusinessNativeBridge.mod('workspaceModeFromString').workspaceModeFromString(modeStr);
  }

  public static workspaceModeToString(mode: number): string {
    return BusinessNativeBridge.mod('workspaceModeToString').workspaceModeToString(mode);
  }

  public static workspaceModeNeedsRestart(activeMode: number, configuredMode: number): boolean {
    return BusinessNativeBridge
      .mod('workspaceModeNeedsRestart')
      .workspaceModeNeedsRestart(activeMode, configuredMode);
  }

  public static guildBuildTemplatesCatalogJson(langCode: string): string {
    return BusinessNativeBridge
      .mod('guildBuildTemplatesCatalogJson')
      .guildBuildTemplatesCatalogJson(langCode);
  }

  public static guildPlanMessageHistoryJson(requestJson: string): string {
    return BusinessNativeBridge
      .mod('guildPlanMessageHistoryJson')
      .guildPlanMessageHistoryJson(requestJson);
  }

  public static guildBuildWatchFrameJson(guildIds: Array<string>): string {
    return BusinessNativeBridge
      .mod('guildBuildWatchFrameJson')
      .guildBuildWatchFrameJson(guildIds);
  }

  public static guildVoiceToggleMicMute(state: NativeVoiceSelfAudioState): NativeVoiceSelfAudioState {
    const rawIn: RawNapiVoiceSelfAudioState = {
      selfMuted: state.selfMuted,
      selfDeafened: state.selfDeafened,
      preDeafenMuted: state.preDeafenMuted
    };
    const next: RawNapiVoiceSelfAudioState = BusinessNativeBridge
      .mod('guildVoiceToggleMicMute')
      .guildVoiceToggleMicMute(rawIn);
    return {
      selfMuted: next.selfMuted,
      selfDeafened: next.selfDeafened,
      preDeafenMuted: next.preDeafenMuted
    };
  }

  public static guildVoiceToggleDeafen(state: NativeVoiceSelfAudioState): NativeVoiceSelfAudioState {
    const rawIn: RawNapiVoiceSelfAudioState = {
      selfMuted: state.selfMuted,
      selfDeafened: state.selfDeafened,
      preDeafenMuted: state.preDeafenMuted
    };
    const next: RawNapiVoiceSelfAudioState = BusinessNativeBridge
      .mod('guildVoiceToggleDeafen')
      .guildVoiceToggleDeafen(rawIn);
    return {
      selfMuted: next.selfMuted,
      selfDeafened: next.selfDeafened,
      preDeafenMuted: next.preDeafenMuted
    };
  }

  public static guildClampParticipantVolumePercent(pct: number): number {
    return BusinessNativeBridge
      .mod('guildClampParticipantVolumePercent')
      .guildClampParticipantVolumePercent(pct);
  }

  public static guildParticipantVolumeToLinearGain(pct: number): number {
    return BusinessNativeBridge
      .mod('guildParticipantVolumeToLinearGain')
      .guildParticipantVolumeToLinearGain(pct);
  }

  public static guildLinearGainToParticipantVolume(gain: number): number {
    return BusinessNativeBridge
      .mod('guildLinearGainToParticipantVolume')
      .guildLinearGainToParticipantVolume(gain);
  }

  public static guildApplyParticipantGainPcm16(
    pcmBuffer: ArrayBuffer | Int16Array | Uint8Array,
    pct: number,
    locallyMuted: boolean = false
  ): boolean {
    return BusinessNativeBridge
      .mod('guildApplyParticipantGainPcm16')
      .guildApplyParticipantGainPcm16(pcmBuffer, pct, locallyMuted);
  }

  public static guildIsSupportedDndDuration(durationMinutes: number): boolean {
    return BusinessNativeBridge
      .mod('guildIsSupportedDndDuration')
      .guildIsSupportedDndDuration(durationMinutes);
  }

  public static guildComputeDndMuteUntilMs(durationMinutes: number, nowMs: number): number {
    return BusinessNativeBridge
      .mod('guildComputeDndMuteUntilMs')
      .guildComputeDndMuteUntilMs(durationMinutes, nowMs);
  }

  public static guildIsDndMutedAt(muteUntilMs: number, nowMs: number): boolean {
    return BusinessNativeBridge
      .mod('guildIsDndMutedAt')
      .guildIsDndMutedAt(muteUntilMs, nowMs);
  }

  public static eventStreamClassifyFrameType(typeName: string): number {
    return BusinessNativeBridge
      .mod('eventStreamClassifyFrameType')
      .eventStreamClassifyFrameType(typeName);
  }

  private static mapSessionSnapshot(
    snap: RawNapiSessionSnapshot,
    rec: SessionLifecycleRecord | undefined
  ): NativeSessionStateSnapshot {
    let phase: number = 0;
    if (snap.phase === 1) phase = 2; // CONNECTING
    else if (snap.phase === 2 || snap.phase === 3 || snap.phase === 4) phase = 3; // IN_MEETING
    else if (snap.phase === 5) phase = 4; // RECONNECTING
    else if (snap.phase === 8) phase = 5; // FAILED
    else if (snap.phase === 7) phase = 6; // ENDED

    const attempt: number = rec !== undefined ? rec.attempt : 0;
    const baseMs: number = rec !== undefined ? rec.policy.reconnectBaseDelayMs : 1000;
    const maxMs: number = rec !== undefined ? rec.policy.reconnectMaxDelayMs : 15000;
    const nextBackoffMs: number = BusinessNativeBridge
      .mod('eventsRetryDelayMs')
      .eventsRetryDelayMs(baseMs, maxMs, attempt, 0);

    return {
      phase: phase,
      attempt: attempt,
      lastErrorCode: rec !== undefined ? rec.lastErrorCode : 0,
      lastErrorMessage: rec !== undefined ? rec.lastErrorMessage : '',
      canPublishMedia: snap.operationalReady || snap.roomPresentable,
      canReconnect: snap.reconnectPending,
      nextBackoffMs: Math.max(0, nextBackoffMs),
      generation: snap.sessionGeneration,
      networkPathKind: rec !== undefined ? rec.networkPathKind : 0
    };
  }

  private static decodeHexBytes(hex: string): Uint8Array | null {
    if (hex.length % 2 !== 0 || hex.length === 0) {
      return null;
    }
    const out: Uint8Array = new Uint8Array(hex.length / 2);
    for (let i: number = 0; i < hex.length; i += 2) {
      const v: number = Number.parseInt(hex.substring(i, i + 2), 16);
      if (Number.isNaN(v)) {
        return null;
      }
      out[i / 2] = v;
    }
    return out;
  }
}
