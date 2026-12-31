// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import { JSON } from '@kit.ArkTS';
import { CohavoraLogger } from './CohavoraLogger';
import nativeKernel, {
  CohavoraOhosNapiModule,
  RawNapiCameraCaptureConfig,
  RawNapiDataTrackSubscribeOptions,
  RawNapiE2eeStatusResult,
  RawNapiEncodedVideoFeedbackResult,
  RawNapiFramePresentationReport,
  RawNapiFrameTraceConfig,
  RawNapiFrameTraceSnapshotResult,
  RawNapiIceServer,
  RawNapiKernelInitResult,
  RawNapiMicCaptureConfig,
  RawNapiParticipantInfo,
  RawNapiRemoteMediaCatalogPublication,
  RawNapiRoomCreateResult,
  RawNapiRoomStats,
  RawNapiRoomStatsResult,
  RawNapiRtcConfig,
  RawNapiScreenCaptureConfig,
  RawNapiSourceCreateResult,
  RawNapiThemeValidationResult,
  RawNapiVideoEncoderCapsResult,
  RawNapiVideoFrameMetadata,
  RawNapiVideoPlane,
  RawNapiViewportIntent,
  RawNapiWbPoint,
  RawNapiWhiteboardProjection,
  RawNapiXComponentStats
} from 'libcohavora_ohos_napi.so';
import {
  CohavoraNativeAbiError,
  EXPECTED_KERNEL_ABI_TAG,
  EXPECTED_KERNEL_ABI_VERSION,
  KernelConnectionState,
  KernelParticipantKind,
  KernelTrackKind,
  KernelTrackSource,
  KernelVideoLayoutMode,
  KernelLocalVideoTarget,
  KernelVideoEncoderPreference,
  KernelVideoFormat,
  NativeAudioSourceConfig,
  NativeCapabilities,
  NativeCaptionPublishOptions,
  NativeConnectOptions,
  NativeCpuVideoPlane,
  NativeDataTrackSubscribeOptions,
  NativeE2eeRatchetResult,
  NativeE2eeStatus,
  NativeEncodedVideoFeedback,
  NativeEncodedVideoPacket,
  NativeFramePresentationReport,
  NativeFrameTraceConfig,
  NativeIceServer,
  NativeMicCaptureConfig,
  NativeOfflineAsrCallback,
  NativePublishAudioOptions,
  NativePublishVideoOptions,
  NativeQosStats,
  KernelSenderOrigin,
  NativeRoomCallbacks,
  NativeRpcCallResult,
  NativeRpcInvocation,
  NativeRpcReturnValue,
  NativeRtcConfig,
  NativeTokenEndpointOptions,
  NativeTokenFetchResult,
  NativeVideoEncoderCapabilities,
  NativeVideoFrameMetadata,
  NativeVideoFrameMetadataInput,
  NativeVideoSourceConfig,
  NativeViewportMediaPlan,
  NativeWhiteboardPoint,
  NativeWhiteboardProjection,
  NativeWhiteboardStrokeInput,
  NativeXComponentMetrics
} from './NativeAbiContract';

const CAP_BIT_E2EE: number = 1;
const CAP_BIT_VIEWPORT_PLAN: number = 2;
const CAP_BIT_WHITEBOARD: number = 4;
const CAP_BIT_NATIVE_VIDEO_PUSH: number = 16;
const CAP_BIT_HW_OHOS_AVCODEC: number = 64;

const C_PIXEL_FORMAT_I420: number = 1;
const C_PIXEL_FORMAT_NV12: number = 2;
const C_PIXEL_FORMAT_RGBA: number = 3;
const C_PIXEL_FORMAT_BGRA: number = 4;

const C_WB_CMD_ADD: number = 0;
const C_WB_CMD_ERASE: number = 1;
const C_WB_CMD_UNDO: number = 2;
const C_WB_CMD_REDO: number = 3;
const C_WB_CMD_CLEAR: number = 4;
const C_WB_CMD_ADD_PAGE: number = 5;
const C_WB_CMD_SELECT_PAGE: number = 6;

const C_WB_OBJ_PEN: number = 0;
const C_WB_OBJ_HIGHLIGHTER: number = 1;
const C_WB_OBJ_LINE: number = 2;
const C_WB_OBJ_RECTANGLE: number = 3;
const C_WB_OBJ_ELLIPSE: number = 4;
const C_WB_OBJ_ARROW: number = 5;
const C_WB_OBJ_TEXT: number = 6;

const WB_DEFAULT_PAGE_WIDTH: number = 1920.0;
const WB_DEFAULT_PAGE_HEIGHT: number = 1080.0;

type PublishObserver = (ok: boolean, trackSid: string, detail: string) => void;
type PublishCompletion = (status: number, trackSid: string, detail: string) => void;

// Native completion can outlive cancellation. Drop the host observer immediately
// but keep the identity of this exact request in the native callback.
class LocalPublication {
  readonly kind: number;
  private observer?: PublishObserver;

  constructor(kind: number, observer?: PublishObserver) {
    this.kind = kind;
    this.observer = observer;
  }

  public finish(ok: boolean, sid: string, detail: string): void {
    const notify = this.observer;
    this.observer = undefined;
    notify?.(ok, sid, detail);
  }

  public cancel(reason: string): void {
    try {
      this.finish(false, '', reason);
    } catch (err) {
      CohavoraLogger.warn('KernelNativeBridge', 'cancelPublication', err as Object);
    }
  }
}

interface RemoteTrackBinding {
  identity: string;
  participantSid: string;
  source: number;
  kind: number;
  muted: boolean;
}

class RoomStateRecord {
  public readonly roomHandle: number;
  public readonly callbacks: NativeRoomCallbacks;
  public readonly knownParticipants: Map<string, string> = new Map<string, string>();
  public readonly knownParticipantSids: Map<string, string> = new Map<string, string>();
  public readonly knownParticipantKinds: Map<string, number> = new Map<string, number>();
  public readonly publishedSidsBySource: Map<number, string> = new Map<number, string>();
  public readonly sourceBySid: Map<string, number> = new Map<string, number>();
  public readonly pendingPublications: Map<number, LocalPublication> = new Map<number, LocalPublication>();
  public readonly unclaimedSids: Map<string, number> = new Map<string, number>();
  public readonly pendingVideoStops: Map<number, (ok: boolean) => void> =
    new Map<number, (ok: boolean) => void>();
  public remoteMediaPlanConfigured: boolean = false;
  public configuredVideoBudget: number = 0;
  public configuredDefaultGridPageSize: number = 0;
  public configuredSidebarLimit: number = 0;
  public viewportRevision: number = 0;
  public readonly remoteTracks = new Map<string, RemoteTrackBinding>();
  public readonly mutedPublications = new Map<string, string>();
  public catalogGeneration: number = 0;
  public catalogRevision: number = -1;
  public lastSharedKey: ArrayBuffer = new ArrayBuffer(0);
  public lastKeyEpoch: number = 0;
  public e2eeEnabled: boolean = false;

  constructor(roomHandle: number, callbacks: NativeRoomCallbacks) {
    this.roomHandle = roomHandle;
    this.callbacks = callbacks;
  }
}

class WhiteboardBindingRecord {
  public readonly wbHandle: number;
  public readonly roomHandle: number;
  public readonly documentId: string;
  public localIdentity: string = '';
  public authorityIdentity: string = '';
  public activePageId: string = 'page-1';
  public pageEpoch: number = 1;
  public interactionEpoch: number = 1;
  public lastSequence: number = -1;
  public lastState: number = -1;
  public lastCanEdit: boolean = false;
  public lastCanAdmin: boolean = false;
  public lastLocked: boolean = false;
  public lastWritersOpen: boolean = true;
  public lastAuthorityIdentity: string = '';
  public cmdSeq: number = 0;
  public latestSnapshotJson: string = '';
  public readonly pageDimensions: Map<string, [number, number]> = new Map<string, [number, number]>();

  constructor(wbHandle: number, roomHandle: number, documentId: string) {
    this.wbHandle = wbHandle;
    this.roomHandle = roomHandle;
    this.documentId = documentId;
  }
}

/**
 * Fail-fast ArkTS -> NAPI bridge for src/kernel_c/cohavora_kernel_c.h.
 * Wraps C++ napi_external opaque handles via numeric registry IDs while invoking
 * libcohavora_ohos_napi.so directly with zero ArkTS state-machine reimplementation.
 */
export class KernelNativeBridge {
  public static readonly PARTICIPANT_KIND_SIP: number = KernelParticipantKind.SIP;
  private static runtimeHandle: number = 0;
  private static nextHandleId: number = 100;
  private static readonly handleRegistry: Map<number, Object> = new Map<number, Object>();
  private static readonly roomRecords: Map<number, RoomStateRecord> = new Map<number, RoomStateRecord>();
  private static readonly dataStreamRooms = new Map<number, number>();
  private static readonly whiteboardRecords: Map<number, WhiteboardBindingRecord> =
    new Map<number, WhiteboardBindingRecord>();
  private static nextWbHandleId: number = 90000;

  public static registerExternalHandle(ext: Object): number {
    KernelNativeBridge.nextHandleId += 1;
    const id: number = KernelNativeBridge.nextHandleId;
    KernelNativeBridge.handleRegistry.set(id, ext);
    return id;
  }

  public static resolveExternalHandle(op: string, handle: number): Object {
    KernelNativeBridge.assertHandle(op, handle);
    const ext: Object | undefined = KernelNativeBridge.handleRegistry.get(handle);
    if (ext === undefined) {
      throw new CohavoraNativeAbiError(op, `Unknown or released native handle: ${handle}`, handle);
    }
    return ext;
  }

  public static releaseExternalHandle(handle: number): Object | null {
    const ext: Object | undefined = KernelNativeBridge.handleRegistry.get(handle);
    KernelNativeBridge.handleRegistry.delete(handle);
    return ext === undefined ? null : ext;
  }

  public static requireNativeModule(operation: string): CohavoraOhosNapiModule {
    const mod: CohavoraOhosNapiModule = nativeKernel;
    if (mod === undefined || mod === null) {
      throw new CohavoraNativeAbiError(
        operation,
        'libcohavora_ohos_napi.so is required and not loaded.'
      );
    }
    return mod;
  }

  public static verifyAbiCompatibility(): number {
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('verifyAbiCompatibility');
    const actualVersion: number = mod.kernelAbiVersion();
    if (actualVersion !== EXPECTED_KERNEL_ABI_VERSION) {
      throw new CohavoraNativeAbiError(
        'verifyAbiCompatibility',
        `Kernel C ABI version mismatch: expected ${EXPECTED_KERNEL_ABI_VERSION}, got ${actualVersion}`,
        actualVersion
      );
    }
    const actualTag: string = mod.kernelAbiTag();
    if (actualTag !== EXPECTED_KERNEL_ABI_TAG) {
      throw new CohavoraNativeAbiError(
        'verifyAbiCompatibility',
        `Kernel C ABI tag mismatch: expected ${EXPECTED_KERNEL_ABI_TAG}, got ${actualTag}`,
        actualVersion
      );
    }
    return actualVersion;
  }

  public static abiVersion(): number {
    return KernelNativeBridge.requireNativeModule('kernelAbiVersion').kernelAbiVersion();
  }

  public static abiTag(): string {
    return KernelNativeBridge.requireNativeModule('kernelAbiTag').kernelAbiTag();
  }

  public static capabilities(): NativeCapabilities {
    const bits: number = KernelNativeBridge
      .requireNativeModule('kernelCapabilities')
      .kernelCapabilities();
    return {
      supportsAudio: true,
      supportsVideo: true,
      supportsScreenShare: (bits & CAP_BIT_NATIVE_VIDEO_PUSH) !== 0,
      supportsDataChannel: true,
      supportsE2ee: (bits & CAP_BIT_E2EE) !== 0,
      supportsWhiteboard: (bits & CAP_BIT_WHITEBOARD) !== 0 || (bits & CAP_BIT_VIEWPORT_PLAN) !== 0,
      supportsVirtualBackground: false
    };
  }

  public static e2eeBackendAvailable(): boolean {
    return KernelNativeBridge
      .requireNativeModule('kernelE2eeBackendAvailable')
      .kernelE2eeBackendAvailable();
  }

  public static setVideoEncoderPreference(preference: KernelVideoEncoderPreference): void {
    let prefStr: string = 'auto';
    if (preference === KernelVideoEncoderPreference.HARDWARE_FIRST) {
      prefStr = 'ohos_avcodec';
    } else if (preference === KernelVideoEncoderPreference.SOFTWARE_ONLY) {
      prefStr = 'software';
    }
    const rc: number = KernelNativeBridge
      .requireNativeModule('kernelSetVideoEncoderPreference')
      .kernelSetVideoEncoderPreference(prefStr);
    KernelNativeBridge.assertStatus('kernelSetVideoEncoderPreference', rc);
  }

  public static setTrustUserCa(trusted: boolean): void {
    const rc: number = KernelNativeBridge
      .requireNativeModule('kernelSetTrustUserCa')
      .kernelSetTrustUserCa(trusted);
    KernelNativeBridge.assertStatus('kernelSetTrustUserCa', rc);
  }

  public static getVideoEncoderPreference(): number {
    const res = KernelNativeBridge
      .requireNativeModule('kernelGetVideoEncoderPreference')
      .kernelGetVideoEncoderPreference();
    if (res.preference === 'ohos_avcodec' || res.preference === 'hardware') {
      return KernelVideoEncoderPreference.HARDWARE_FIRST;
    }
    if (res.preference === 'software') {
      return KernelVideoEncoderPreference.SOFTWARE_ONLY;
    }
    return KernelVideoEncoderPreference.AUTO;
  }

  public static getVideoEncoderCapabilities(): NativeVideoEncoderCapabilities {
    const raw: RawNapiVideoEncoderCapsResult = KernelNativeBridge
      .requireNativeModule('kernelGetVideoEncoderCapabilities')
      .kernelGetVideoEncoderCapabilities();
    const prefRes = KernelNativeBridge
      .requireNativeModule('kernelGetVideoEncoderPreference')
      .kernelGetVideoEncoderPreference();
    const hwAvail: boolean = raw.ohosAvcodecH264 || raw.ohosAvcodecH265;
    const hwEncParts: Array<string> = [];
    if (raw.ohosAvcodecH264) {
      hwEncParts.push(raw.ohosHwH264Name.length > 0 ? `H.264(${raw.ohosHwH264Name})` : 'H.264');
    }
    if (raw.ohosAvcodecH265) {
      hwEncParts.push(raw.ohosHwH265Name.length > 0 ? `H.265(${raw.ohosHwH265Name})` : 'H.265');
    }
    const swEncParts: Array<string> = [];
    if (raw.ohosOpenH264) {
      swEncParts.push('H.264(OpenH264)');
    } else if (raw.ohosSwH264) {
      swEncParts.push(raw.ohosSwH264Name.length > 0 ? `H.264(${raw.ohosSwH264Name})` : 'H.264(OHOS SW)');
    }
    if (raw.ohosSwH265) {
      swEncParts.push(raw.ohosSwH265Name.length > 0 ? `H.265(${raw.ohosSwH265Name})` : 'H.265(OHOS SW)');
    }
    if (raw.ohosSwVp8) swEncParts.push('VP8');
    if (raw.ohosSwVp9) swEncParts.push('VP9');
    if (raw.ohosSwAv1) swEncParts.push('AV1');

    const hwDecParts: Array<string> = [];
    if (raw.ohosDecHwH264) hwDecParts.push('H.264');
    if (raw.ohosDecHwH265) hwDecParts.push('H.265');
    if (raw.ohosDecHwVp8) hwDecParts.push('VP8');
    if (raw.ohosDecHwVp9) hwDecParts.push('VP9');
    if (raw.ohosDecHwAv1) hwDecParts.push('AV1');

    const swDecParts: Array<string> = ['VP8', 'VP9', 'AV1(dav1d)'];
    if (raw.ohosDecSwH264) swDecParts.push('H.264');
    if (raw.ohosDecSwH265) swDecParts.push('H.265');

    const encoderSummary: string =
      `HW: ${hwEncParts.length > 0 ? hwEncParts.join(', ') : 'None'} | SW: ${swEncParts.join(', ')}`;
    const decoderSummary: string =
      `HW: ${hwDecParts.length > 0 ? hwDecParts.join(', ') : 'None'} | SW: ${swDecParts.join(', ')}`;
    const activeCodec: string = hwAvail
      ? `${hwEncParts.join(' / ')} + SW(${swEncParts.length})`
      : `SW Only (${swEncParts.join(' / ')})`;

    return {
      preferredCodec: prefRes.preference.length > 0 ? prefRes.preference : 'auto',
      softwareAvailable: true,
      hardwareAvailable: hwAvail,
      avcodecOhosAvailable: hwAvail,
      activeCodec: activeCodec,
      hwH264: raw.ohosAvcodecH264,
      hwH265: raw.ohosAvcodecH265,
      swH264: raw.ohosSwH264 || raw.ohosOpenH264,
      swH265: raw.ohosSwH265,
      swVp8: raw.ohosSwVp8,
      swVp9: raw.ohosSwVp9,
      swAv1: raw.ohosSwAv1,
      openH264Available: raw.ohosOpenH264,
      hwH264Name: raw.ohosHwH264Name,
      hwH265Name: raw.ohosHwH265Name,
      swH264Name: raw.ohosSwH264Name,
      swH265Name: raw.ohosSwH265Name,
      decHwH264: raw.ohosDecHwH264,
      decSwH264: raw.ohosDecSwH264,
      decHwH265: raw.ohosDecHwH265,
      decSwH265: raw.ohosDecSwH265,
      decHwVp8: raw.ohosDecHwVp8,
      decHwVp9: raw.ohosDecHwVp9,
      decHwAv1: raw.ohosDecHwAv1,
      decHwH264Name: raw.ohosDecHwH264Name,
      decHwH265Name: raw.ohosDecHwH265Name,
      encoderSummary: encoderSummary,
      decoderSummary: decoderSummary
    };
  }

  public static ensureRuntimeInitialized(appName: string = 'Cohavora-OHOS', logLevel: number = 2): number {
    KernelNativeBridge.verifyAbiCompatibility();
    if (KernelNativeBridge.runtimeHandle > 0 && KernelNativeBridge.handleRegistry.has(KernelNativeBridge.runtimeHandle)) {
      CohavoraLogger.setNativeReady(true);
      return KernelNativeBridge.runtimeHandle;
    }
    const osVer: string = deviceInfo.osFullName && deviceInfo.osFullName.length > 0
      ? deviceInfo.osFullName
      : `HarmonyOS-${deviceInfo.sdkApiVersion}`;
    const res: RawNapiKernelInitResult = KernelNativeBridge
      .requireNativeModule('kernelInit')
      .kernelInit({
        platformIdentity: {
          os: 'HarmonyOS',
          osVersion: `${osVer}-log${logLevel}`,
          deviceModel: appName
        },
        disableWebrtcInit: false,
        tlsTrust: {
          mode: 0
        }
      });
    KernelNativeBridge.assertStatus('kernelInit', res.status);
    if (res.runtime === null) {
      throw new CohavoraNativeAbiError('kernelInit', 'Native kernel runtime object was null.', res.status);
    }
    const handle: number = KernelNativeBridge.registerExternalHandle(res.runtime);
    KernelNativeBridge.runtimeHandle = handle;
    CohavoraLogger.setNativeReady(true);
    return handle;
  }

  public static shutdownRuntime(): void {
    if (KernelNativeBridge.runtimeHandle <= 0) {
      return;
    }
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(KernelNativeBridge.runtimeHandle);
    KernelNativeBridge.runtimeHandle = 0;
    CohavoraLogger.setNativeReady(false);
    if (ext !== null) {
      KernelNativeBridge.requireNativeModule('kernelShutdown').kernelShutdown(ext);
    }
  }

  public static roomCreate(callbacks: NativeRoomCallbacks): number {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    const runtimeExt: Object = KernelNativeBridge.resolveExternalHandle('roomCreate.runtime', runtimeHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomCreate');

    const holder: Array<RoomStateRecord | null> = [null];
    const res: RawNapiRoomCreateResult = mod.roomCreate(runtimeExt, {
      onConnectionStateChanged: (state: number): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle) && state === KernelConnectionState.CONNECTING) {
          rec.callbacks.onConnectionState?.(state, 0, '');
        }
      },
      onConnected: (): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle)) {
          rec.callbacks.onConnectionState?.(KernelConnectionState.CONNECTED, 0, '');
          KernelNativeBridge.syncRoomParticipants(rec);
        }
      },
      onDisconnected: (reasonCode: number, detail: string): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle)) {
          rec.callbacks.onConnectionState?.(KernelConnectionState.DISCONNECTED, reasonCode, detail);
        }
      },
      onReconnecting: (): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle)) {
          rec.callbacks.onConnectionState?.(KernelConnectionState.RECONNECTING, 0, '');
        }
      },
      onReconnected: (): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle)) {
          rec.callbacks.onConnectionState?.(KernelConnectionState.CONNECTED, 0, '');
          KernelNativeBridge.syncRoomParticipants(rec);
        }
      },
      onError: (_status: number, detail: string): void => {
        const rec: RoomStateRecord | null = holder[0];
        if (rec !== null && KernelNativeBridge.roomRecords.has(rec.roomHandle)) {
          // Do not forward cohavora_status as RoomDisconnectReason (e.g. INVALID_ARGUMENT=1 != UserLeave=1).
          rec.callbacks.onConnectionState?.(KernelConnectionState.FAILED, 0, detail);
        }
      }
    });

    KernelNativeBridge.assertStatus('roomCreate', res.status);
    if (res.room === null) {
      throw new CohavoraNativeAbiError('roomCreate', 'Native room handle was null.', res.status);
    }
    const roomHandle: number = KernelNativeBridge.registerExternalHandle(res.room);
    const rec: RoomStateRecord = new RoomStateRecord(roomHandle, callbacks);
    holder[0] = rec;
    KernelNativeBridge.roomRecords.set(roomHandle, rec);

    mod.roomSetMediaCallbacks(res.room, {
      deliverVideoFramesToJs: false,
      deliverAudioFramesToJs: false,
      onRemoteTrackSubscribed: (identity: string, trackSid: string, kind: number, source: number, sid: string): void => {
        if (!trackSid || !KernelNativeBridge.acceptRemoteEvent(rec, identity, sid)) return;
        const muted = rec.mutedPublications.get(trackSid) === sid;
        rec.remoteTracks.set(trackSid, {
          identity: identity, participantSid: sid, source: source, kind: kind, muted: muted
        });
        rec.callbacks.onTrackEvent?.(0, identity, trackSid, source, kind, muted, trackSid, sid);
      },
      onRemoteTrackUnsubscribed: (identity: string, trackSid: string, kind: number, sid: string): void => {
        if (!KernelNativeBridge.acceptRemoteEvent(rec, identity, sid)) return;
        const track = rec.remoteTracks.get(trackSid);
        if (track === undefined || track.identity !== identity || track.participantSid !== sid || track.kind !== kind) return;
        rec.remoteTracks.delete(trackSid);
        rec.callbacks.onTrackEvent?.(1, identity, trackSid, track.source, kind, false, trackSid, sid);
      },
      onRemoteVoiceActivity: (identity: string, trackSid: string, speaking: boolean, sid: string): void => {
        if (!KernelNativeBridge.acceptAudioEvent(rec, identity, trackSid, sid)) return;
        rec.callbacks.onRemoteVoiceActivity?.(identity, trackSid, speaking, sid);
      },
      onRemoteAudioFrame: (
        participantIdentity: string,
        trackSid: string,
        pcm16: Int16Array,
        sampleRate: number,
        channels: number,
        participantSid: string
      ): void => {
        if (!KernelNativeBridge.acceptAudioEvent(rec, participantIdentity, trackSid, participantSid)) return;
        rec.callbacks.onRemoteAudioFrame?.(participantIdentity, trackSid, pcm16, sampleRate, channels, participantSid);
      }
    });

    mod.roomSetDataCallbacks(res.room, {
      onDataReceived: (participantIdentity: string, topic: string, payload: Uint8Array, origin: number,
        participantSid: string): void => {
        if (KernelNativeBridge.roomRecords.get(roomHandle) !== rec) return;
        if (origin === KernelSenderOrigin.REMOTE) {
          if (!KernelNativeBridge.acceptRemoteEvent(rec, participantIdentity, participantSid)) return;
        } else if (origin !== KernelSenderOrigin.SERVER || participantIdentity || participantSid) return;
        const buf: ArrayBuffer = KernelNativeBridge.copyUint8ToArrayBuffer(payload);
        rec.callbacks.onDataPacket?.(participantIdentity, topic, buf, true, origin as KernelSenderOrigin, participantSid);
      },
      onRemoteDataTrackPublished: (
        participantIdentity: string,
        trackSid: string,
        trackName: string,
        usesE2ee: boolean,
        participantSid?: string
      ): void => {
        if (KernelNativeBridge.roomRecords.get(roomHandle) !== rec) return;
        rec.callbacks.onRemoteDataTrackPublished?.(participantIdentity, trackSid, trackName, usesE2ee, participantSid);
      },
      onRemoteDataTrackUnpublished: (participantIdentity: string, trackSid: string, participantSid?: string): void => {
        if (KernelNativeBridge.roomRecords.get(roomHandle) !== rec) return;
        rec.callbacks.onRemoteDataTrackUnpublished?.(participantIdentity, trackSid, participantSid);
      },
      onTextStreamReceived: (participantIdentity: string, topic: string, streamId: string, text: string,
        participantSid: string): void => {
        if (!KernelNativeBridge.acceptRemoteEvent(rec, participantIdentity, participantSid)) return;
        rec.callbacks.onTextStream?.(participantIdentity, topic, streamId, text, participantSid);
      },
      onTranscriptionSegment: (
        speakerIdentity: string,
        segmentId: string,
        text: string,
        sourceText: string,
        language: string,
        startTimeMs: number,
        isFinal: boolean,
        isTranslated: boolean,
        speakerSid?: string
      ): void => {
        if (KernelNativeBridge.roomRecords.get(roomHandle) !== rec) return;
        if (speakerSid && !KernelNativeBridge.acceptSpeaker(rec, speakerIdentity, speakerSid)) return;
        rec.callbacks.onTranscriptionSegment?.(
          speakerIdentity,
          segmentId,
          text,
          sourceText,
          language,
          startTimeMs,
          isFinal,
          isTranslated,
          speakerSid
        );
      },
      onSipDtmfReceived: (participantIdentity: string, code: number, digit: string): void => {
        if (!KernelNativeBridge.roomRecords.has(roomHandle)) return;
        rec.callbacks.onSipDtmf?.(participantIdentity, code, digit);
      }
    });

    mod.roomSetE2eeCallbacks(res.room, {
      onE2eeStateChanged: (participantIdentity: string, trackSid: string, state: number): void => {
        if (!KernelNativeBridge.roomRecords.has(roomHandle)) return;
        rec.callbacks.onE2eeStateChanged?.(participantIdentity, trackSid, state);
      }
    });

    return roomHandle;
  }

  public static roomDestroy(roomHandle: number): void {
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(roomHandle);
    KernelNativeBridge.roomRecords.delete(roomHandle);
    KernelNativeBridge.dataStreamRooms.forEach((owner: number, handle: number): void => {
      if (owner !== roomHandle) return;
      try {
        KernelNativeBridge.remoteDataTrackDestroy(handle);
      } catch (err) {
        CohavoraLogger.warn('KernelNativeBridge', 'retireDataStream', err as Object);
      }
    });
    const orphanWbHandles: Array<number> = [];
    KernelNativeBridge.whiteboardRecords.forEach((wbRec: WhiteboardBindingRecord, wbId: number) => {
      if (wbRec.roomHandle === roomHandle) {
        orphanWbHandles.push(wbId);
      }
    });
    for (let i: number = 0; i < orphanWbHandles.length; i++) {
      KernelNativeBridge.whiteboardRecords.delete(orphanWbHandles[i]);
    }
    if (rec !== undefined) {
      KernelNativeBridge.zeroArrayBuffer(rec.lastSharedKey);
      rec.lastSharedKey = new ArrayBuffer(0);
      rec.lastKeyEpoch = 0;
      rec.unclaimedSids.clear();
      rec.pendingPublications.forEach((request: LocalPublication): void => {
        request.cancel('Room destroyed before track publish completed');
      });
      rec.pendingPublications.clear();
      rec.pendingVideoStops.forEach((finish: (ok: boolean) => void): void => finish(false));
      rec.pendingVideoStops.clear();
    }
    if (ext !== null) {
      const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomDestroy');
      try {
        mod.xcomponentUnbindAllForRoom(ext);
      } finally {
        mod.roomDestroy(ext);
      }
    }
  }

  public static roomAttachRecorder(roomHandle: number, recorderHandle: number): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomAttachRecorder.room', roomHandle);
    const recExt: Object | null = recorderHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('roomAttachRecorder.rec', recorderHandle)
      : null;
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomAttachRecorder')
      .roomAttachRecorder(roomExt, recExt);
    KernelNativeBridge.assertStatus('roomAttachRecorder', rc);
  }

  public static roomSetRemoteAudioPcmEnabled(roomHandle: number, enabled: boolean): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetRemoteAudioPcmEnabled', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomSetRemoteAudioPcmEnabled')
      .roomSetRemoteAudioPcmEnabled(roomExt, enabled);
    KernelNativeBridge.assertStatus('roomSetRemoteAudioPcmEnabled', rc);
  }

  public static roomSetParticipantVolume(roomHandle: number, identity: string, volume: number): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetParticipantVolume', roomHandle);
    const cleanIdentity: string = identity.trim();
    if (cleanIdentity.length === 0) {
      return 0;
    }
    const safeVol: number = Number.isFinite(volume) ? Math.max(0.0, Math.min(2.0, volume)) : 1.0;
    return KernelNativeBridge
      .requireNativeModule('roomSetParticipantVolume')
      .roomSetParticipantVolume(roomExt, cleanIdentity, safeVol);
  }

  public static roomSetParticipantMuted(roomHandle: number, identity: string, muted: boolean): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetParticipantMuted', roomHandle);
    const cleanIdentity: string = identity.trim();
    if (cleanIdentity.length === 0) {
      return 0;
    }
    return KernelNativeBridge
      .requireNativeModule('roomSetParticipantMuted')
      .roomSetParticipantMuted(roomExt, cleanIdentity, muted);
  }

  public static normalizeGridPageSize(raw: number | undefined, fallback: number = 4): number {
    if (raw === undefined || !Number.isFinite(raw) || raw <= 0) {
      return fallback;
    }
    const val: number = Math.floor(raw);
    if (val <= 4) return 4;
    if (val <= 9) return 9;
    if (val <= 16) return 16;
    if (val <= 25) return 25;
    return 49;
  }

  public static roomConnectAsync(roomHandle: number, options: NativeConnectOptions): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomConnectAsync', roomHandle);
    const allowInsecure: boolean =
      (options.allowInsecureTransport ?? false) || options.url.trim().toLowerCase().startsWith('ws://');
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomConnectAsync');

    const defaultPageSize: number = KernelNativeBridge.normalizeGridPageSize(options.defaultGridPageSize, 4);
    const videoBudget: number = options.videoBudget !== undefined && options.videoBudget > 0
      ? Math.min(49, Math.floor(options.videoBudget))
      : defaultPageSize;
    const sidebarLimit: number = options.sidebarLimit !== undefined && options.sidebarLimit > 0
      ? Math.min(49, Math.floor(options.sidebarLimit))
      : (defaultPageSize >= 9 ? 4 : 3);

    if (!options.autoSubscribe && rec !== undefined && !rec.remoteMediaPlanConfigured) {
      const cfgRc: number = mod.roomConfigureRemoteMediaPlan(
        roomExt,
        {
          videoBudget: videoBudget,
          defaultGridPageSize: defaultPageSize,
          sidebarLimit: sidebarLimit,
          coalesceWindowMs: 15
        },
        {
          onPlanApplied: (_res: Object): void => {
            if (KernelNativeBridge.roomRecords.has(roomHandle)) {
              KernelNativeBridge.syncRoomParticipants(rec);
            }
          },
          onCatalogChanged: (generation: number, revision: number,
            publications: Array<RawNapiRemoteMediaCatalogPublication>): void => {
            KernelNativeBridge.syncRemoteCatalog(rec, generation, revision, publications);
          }
        }
      );
      if (cfgRc === 0) {
        rec.remoteMediaPlanConfigured = true;
        rec.configuredVideoBudget = videoBudget;
        rec.configuredDefaultGridPageSize = defaultPageSize;
        rec.configuredSidebarLimit = sidebarLimit;
        rec.viewportRevision += 1;
        mod.roomSubmitViewportIntent(roomExt, {
          viewRevision: rec.viewportRevision,
          layoutMode: KernelVideoLayoutMode.AUTO,
          speakerLayout: 0,
          stageContent: 0,
          page: 0,
          pageSize: defaultPageSize,
          stageWidth: 360,
          stageHeight: 640,
          devicePixelRatio: 2.0,
          remoteVideoEnabled: true,
          windowVisible: true,
          minimized: false,
          speakingOnly: false,
          localParticipantPresent: true,
          localScreenSharePresent: false,
          pinnedLocalTarget: KernelLocalVideoTarget.NONE
        });
      }
    }

    let rawRtcConfig: RawNapiRtcConfig | undefined = undefined;
    if (options.rtcConfig !== undefined) {
      const rawServers: Array<RawNapiIceServer> = [];
      for (let i: number = 0; i < options.rtcConfig.iceServers.length; i++) {
        const s: NativeIceServer = options.rtcConfig.iceServers[i];
        rawServers.push({
          urls: s.urls,
          username: s.username,
          credential: s.credential
        });
      }
      rawRtcConfig = {
        iceServers: rawServers,
        iceTransportType: options.rtcConfig.iceTransportType,
        continualGatheringPolicy: options.rtcConfig.continualGatheringPolicy,
        forceRelay: options.rtcConfig.forceRelay
      };
    }

    const effectiveAutoSubscribe: boolean =
      options.autoSubscribe || (rec !== undefined && !rec.remoteMediaPlanConfigured);
    const rc: number = mod.roomConnectAsync(
      roomExt,
      {
        url: options.url,
        token: options.token,
        connectTimeoutMs: options.connectTimeoutMs,
        autoSubscribe: effectiveAutoSubscribe,
        allowInsecureTransport: allowInsecure,
        signalingOnly: options.signalingOnly ?? false,
        adaptiveStream: options.adaptiveStream,
        autoSubscribeDataTrack: options.autoSubscribeDataTrack,
        enablePacketTrailer: options.enablePacketTrailer,
        rtcConfig: rawRtcConfig
      },
      (status: number, detail: string): void => {
        if (status !== 0 && rec !== undefined && KernelNativeBridge.roomRecords.has(roomHandle)) {
          rec.callbacks.onConnectionState?.(KernelConnectionState.FAILED, status, detail);
        }
      }
    );
    KernelNativeBridge.assertStatus('roomConnectAsync', rc);
  }

  public static roomDisconnect(roomHandle: number): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomDisconnectAsync', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomDisconnectAsync')
      .roomDisconnectAsync(roomExt, (_st: number, _detail: string): void => {});
    KernelNativeBridge.assertStatus('roomDisconnectAsync', rc);
  }

  public static roomGetState(roomHandle: number): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomConnectionState', roomHandle);
    return KernelNativeBridge.requireNativeModule('roomConnectionState').roomConnectionState(roomExt);
  }

  private static publishLocalTrack(
    roomHandle: number, source: number, kind: number, video: boolean, observer: PublishObserver | undefined,
    submit: (done: PublishCompletion) => number
  ): string {
    const rec = KernelNativeBridge.roomRecords.get(roomHandle);
    const op = video ? 'roomPublishVideoTrackAsync' : 'roomPublishAudioTrackAsync';
    if (rec === undefined || rec.pendingPublications.has(source) || rec.publishedSidsBySource.has(source)) {
      throw new CohavoraNativeAbiError(op, 'Room unavailable or source already publishing');
    }
    const request = new LocalPublication(kind, observer);
    rec.pendingPublications.set(source, request);
    let completed: boolean = false;
    const done = (status: number, sid: string, detail: string): void => {
      if (completed) return;
      completed = true;
      if (KernelNativeBridge.roomRecords.get(roomHandle) !== rec) return;
      const success = status === 0 && sid.length > 0;
      if (rec.pendingPublications.get(source) !== request) {
        if (success) {
          rec.unclaimedSids.set(sid, kind);
          KernelNativeBridge.retireUnclaimedSids(rec);
        }
        return;
      }
      rec.pendingPublications.delete(source);
      const accepted = success && KernelNativeBridge.handleRegistry.has(source) && !rec.sourceBySid.has(sid);
      if (accepted) {
        rec.publishedSidsBySource.set(source, sid);
        rec.sourceBySid.set(sid, source);
      }
      KernelNativeBridge.retireUnclaimedSids(rec);
      const label = video ? 'Video' : 'Audio';
      request.finish(accepted, accepted ? sid : '', accepted || detail.length > 0
        ? detail : `${label} publish failed (status=${status})`);
    };
    try {
      KernelNativeBridge.assertStatus(op, submit(done));
    } catch (err) {
      // A synchronous rejection has no completion. Never detach a retry that
      // the original callback may have registered reentrantly.
      if (rec.pendingPublications.get(source) === request) {
        rec.pendingPublications.delete(source);
        KernelNativeBridge.retireUnclaimedSids(rec);
      }
      throw err as Error;
    }
    return video ? `pending_video:${source}` : `pending_audio:${source}`;
  }

  private static cancelPublication(rec: RoomStateRecord, source: number): void {
    const request = rec.pendingPublications.get(source);
    if (request === undefined) return;
    rec.pendingPublications.delete(source);
    request.cancel('Source cancelled or destroyed during publish');
    KernelNativeBridge.retireUnclaimedSids(rec);
  }

  private static retireUnclaimedSids(rec: RoomStateRecord): void {
    if (rec.unclaimedSids.size === 0) return;
    rec.unclaimedSids.forEach((kind: number, sid: string): void => {
      // The replacement's ACK can arrive after the cancelled source's ACK.
      // Its SID (or a reconnect alias) cannot be classified until then.
      let waiting: boolean = false;
      rec.pendingPublications.forEach((pending: LocalPublication): void => {
        if (pending.kind === kind) waiting = true;
      });
      if (waiting) return;
      rec.unclaimedSids.delete(sid);
      try {
        KernelNativeBridge.releaseTrackSid(rec.roomHandle, sid, 0, true);
      } catch (err) {
        CohavoraLogger.warn('KernelNativeBridge', 'cancelPublishUnpublish', err as Object);
      }
    });
  }

  public static roomPublishAudioTrack(
    roomHandle: number,
    audioSourceHandle: number,
    options: NativePublishAudioOptions,
    onPublished?: (ok: boolean, trackSid: string, detail: string) => void
  ): string {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishAudioTrack.room', roomHandle);
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishAudioTrack.source', audioSourceHandle);
    return KernelNativeBridge.publishLocalTrack(
      roomHandle, audioSourceHandle, options.source, false, onPublished, (done: PublishCompletion): number => {
        return KernelNativeBridge.requireNativeModule('roomPublishAudioTrackAsync')
          .roomPublishAudioTrackAsync(roomExt, srcExt, {
            source: options.source,
            trackName: options.name,
            dtx: options.dtx,
            red: options.red
          }, done);
      }
    );
  }

  public static roomPublishAudioTrackConfirmed(
    roomHandle: number,
    audioSourceHandle: number,
    options: NativePublishAudioOptions
  ): Promise<string> {
    return new Promise<string>((resolve, reject) => {
      try {
        KernelNativeBridge.roomPublishAudioTrack(
          roomHandle,
          audioSourceHandle,
          options,
          (ok: boolean, trackSid: string, detail: string): void => {
            if (ok && trackSid.length > 0) {
              resolve(trackSid);
            } else {
              reject(
                new CohavoraNativeAbiError(
                  'roomPublishAudioTrackAsync',
                  detail.length > 0 ? detail : 'Audio track publish was rejected'
                )
              );
            }
          }
        );
      } catch (err) {
        reject(err as Error);
      }
    });
  }

  public static roomPublishVideoTrack(
    roomHandle: number,
    videoSourceHandle: number,
    options: NativePublishVideoOptions,
    onPublished?: (ok: boolean, trackSid: string, detail: string) => void
  ): string {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishVideoTrack.room', roomHandle);
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishVideoTrack.source', videoSourceHandle);
    const requestedCodec: string =
      options.videoCodec !== undefined && options.videoCodec.trim().length > 0
        ? options.videoCodec.trim().toLowerCase()
        : 'auto';
    return KernelNativeBridge.publishLocalTrack(
      roomHandle, videoSourceHandle, options.source, true, onPublished, (done: PublishCompletion): number => {
        return KernelNativeBridge.requireNativeModule('roomPublishVideoTrackAsync')
          .roomPublishVideoTrackAsync(roomExt, srcExt, {
            source: options.source,
            trackName: options.name,
            videoCodec: requestedCodec,
            fps: options.fps,
            maxBitrateBps: options.maxBitrateBps,
            simulcast: options.simulcast,
            frameMetadataFlags: options.frameMetadataFlags,
            encoderBackend: options.encoderBackend
          }, done);
      }
    );
  }

  public static roomPublishVideoTrackConfirmed(
    roomHandle: number,
    videoSourceHandle: number,
    options: NativePublishVideoOptions
  ): Promise<string> {
    return new Promise<string>((resolve, reject) => {
      try {
        KernelNativeBridge.roomPublishVideoTrack(
          roomHandle,
          videoSourceHandle,
          options,
          (ok: boolean, trackSid: string, detail: string): void => {
            if (ok && trackSid.length > 0) {
              resolve(trackSid);
            } else {
              reject(
                new CohavoraNativeAbiError(
                  'roomPublishVideoTrackAsync',
                  detail.length > 0 ? detail : 'Video track publish was rejected'
                )
              );
            }
          }
        );
      } catch (err) {
        reject(err as Error);
      }
    });
  }

  private static pendingSource(sid: string): number {
    if (!sid.startsWith('pending_audio:') && !sid.startsWith('pending_video:')) return 0;
    return Number(sid.substring(sid.indexOf(':') + 1));
  }

  // A replacement camera must not race an old sender's asynchronous removal.
  // Keep the source and its SID retryable until native retirement is confirmed.
  public static roomRetireVideoTrackConfirmed(room: number, source: number): Promise<boolean> {
    const rec = KernelNativeBridge.roomRecords.get(room);
    if (rec === undefined || rec.pendingVideoStops.has(source) ||
      !KernelNativeBridge.handleRegistry.has(source)) return Promise.resolve(false);
    const original = rec.publishedSidsBySource.get(source);
    if (original === undefined || rec.sourceBySid.get(original) !== source) return Promise.resolve(false);
    const ext = KernelNativeBridge.resolveExternalHandle('roomUnpublishTrackAsync', room);
    const sid = KernelNativeBridge.resolveSidToken(room, ext, original);
    const owner = rec.sourceBySid.get(sid);
    if (sid.length === 0 || (owner !== undefined && owner !== source)) return Promise.resolve(false);

    return new Promise<boolean>((resolve) => {
      const finish = (ok: boolean): void => {
        if (rec.pendingVideoStops.get(source) !== finish) return;
        rec.pendingVideoStops.delete(source);
        const current = rec.publishedSidsBySource.get(source);
        if (!ok || KernelNativeBridge.roomRecords.get(room) !== rec || current === undefined ||
          (current !== original && current !== sid) || rec.sourceBySid.get(current) !== source) {
          resolve(false);
          return;
        }
        rec.sourceBySid.delete(current);
        rec.publishedSidsBySource.delete(source);
        resolve(true);
      };
      rec.pendingVideoStops.set(source, finish);
      let received: boolean = false;
      try {
        const rc = KernelNativeBridge.requireNativeModule('roomUnpublishTrackAsync')
          .roomUnpublishTrackAsync(ext, sid, (status: number, _detail: string): void => {
            if (received || rec.pendingVideoStops.get(source) !== finish) return;
            received = true;
            if (status === 0) {
              finish(true);
              return;
            }
            // A timed-out earlier removal may have finished late. Only an
            // explicit NOT_FOUND for this source can confirm its absence.
            KernelNativeBridge.roomSetTrackMutedAsync(room, `pending_video:${source}`, true)
              .then((result: number): void => finish(result === 15))
              .catch((): void => finish(false));
          });
        if (rc !== 0 && !received) finish(false);
      } catch (_err) {
        finish(false);
      }
    });
  }

  public static roomUnpublishTrack(roomHandle: number, trackSid: string, expectedSource: number = 0): void {
    const pending = KernelNativeBridge.pendingSource(trackSid);
    if (pending > 0) {
      if (expectedSource > 0 && pending !== expectedSource) return;
      const rec = KernelNativeBridge.roomRecords.get(roomHandle);
      if (rec !== undefined && rec.pendingPublications.has(pending)) {
        KernelNativeBridge.cancelPublication(rec, pending);
        return;
      }
    }
    KernelNativeBridge.releaseTrackSid(roomHandle, trackSid, pending > 0 ? pending : expectedSource, false);
  }

  private static releaseTrackSid(roomHandle: number, trackSid: string, owner: number, unclaimed: boolean): void {
    const rec = KernelNativeBridge.roomRecords.get(roomHandle);
    const original = rec?.sourceBySid.get(trackSid);
    if (original !== undefined && (unclaimed || (owner > 0 && original !== owner))) return;
    // A source-scoped stop is idempotent even after a newer SID has retired.
    if (owner > 0 && !rec?.publishedSidsBySource.has(owner)) return;
    const roomExt = KernelNativeBridge.resolveExternalHandle('roomUnpublishTrackAsync', roomHandle);
    const resolvedSid = KernelNativeBridge.resolveSidToken(roomHandle, roomExt, trackSid);
    if (resolvedSid.length === 0 || resolvedSid.startsWith('pending_')) return;
    const bound = rec?.sourceBySid.get(resolvedSid);
    if (bound !== undefined && (unclaimed || (owner > 0 && bound !== owner))) return;
    const rc = KernelNativeBridge.requireNativeModule('roomUnpublishTrackAsync')
      .roomUnpublishTrackAsync(roomExt, resolvedSid, (_st: number, _detail: string): void => {});
    KernelNativeBridge.assertStatus('roomUnpublishTrackAsync', rc);
    // Keep ownership on submission failure so the same stop can be retried.
    if (rec !== undefined) {
      const source = owner > 0 ? owner : (bound ?? original);
      if (source === undefined) return;
      const previous = rec.publishedSidsBySource.get(source);
      if (previous !== undefined && rec.sourceBySid.get(previous) === source) rec.sourceBySid.delete(previous);
      rec.publishedSidsBySource.delete(source);
    }
  }

  public static roomResolveLocalTrackSid(roomHandle: number, trackSid: string, expectedSource: number = 0): string {
    if (roomHandle <= 0 || trackSid.trim().length === 0 || !KernelNativeBridge.handleRegistry.has(roomHandle)) {
      return '';
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomResolveLocalTrackSid', roomHandle);
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    let candidateSid: string = trackSid.trim();
    const pending = KernelNativeBridge.pendingSource(candidateSid);
    if (pending > 0) {
      if (expectedSource > 0 && expectedSource !== pending) return '';
      candidateSid = rec?.publishedSidsBySource.get(pending) ?? '';
    }
    const owner = pending > 0 ? pending : expectedSource;
    const original = rec?.sourceBySid.get(candidateSid);
    if (owner > 0 && original !== undefined && original !== owner) return '';
    if (candidateSid.length === 0) {
      return '';
    }
    const resolved = KernelNativeBridge
      .requireNativeModule('roomResolveLocalTrackSid')
      .roomResolveLocalTrackSid(roomExt, candidateSid);
    if (resolved.status === 0 && resolved.trackSid.trim().length > 0) {
      const liveSid: string = resolved.trackSid.trim();
      const liveOwner = rec?.sourceBySid.get(liveSid);
      const expected = owner > 0 ? owner : original;
      if (expected !== undefined && liveOwner !== undefined && liveOwner !== expected) return '';
      if (rec !== undefined && liveSid !== candidateSid && original !== undefined) {
        rec.sourceBySid.delete(candidateSid);
        rec.sourceBySid.set(liveSid, original);
        rec.publishedSidsBySource.set(original, liveSid);
      }
      return liveSid;
    }
    return '';
  }

  public static roomSetTrackMuted(
    roomHandle: number,
    trackSid: string,
    muted: boolean,
    onComplete?: (status: number, detail: string) => void
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetTrackMuted', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomSetLocalTrackMutedAsync');
    const done = (s: number, d: string): void => {
      onComplete?.(s, d);
    };
    if (trackSid.startsWith('pending_audio:')) {
      const srcHandle: number = Number(trackSid.substring('pending_audio:'.length));
      if (srcHandle > 0 && KernelNativeBridge.handleRegistry.has(srcHandle)) {
        const srcExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetLocalAudioMutedAsync', srcHandle);
        const rc: number = mod.roomSetLocalAudioMutedAsync(roomExt, srcExt, muted, done);
        KernelNativeBridge.assertStatus('roomSetLocalAudioMutedAsync', rc);
        return;
      }
    }
    if (trackSid.startsWith('pending_video:')) {
      const srcHandle: number = Number(trackSid.substring('pending_video:'.length));
      if (srcHandle > 0 && KernelNativeBridge.handleRegistry.has(srcHandle)) {
        const srcExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetLocalVideoMutedAsync', srcHandle);
        const rc: number = mod.roomSetLocalVideoMutedAsync(roomExt, srcExt, muted, done);
        KernelNativeBridge.assertStatus('roomSetLocalVideoMutedAsync', rc);
        return;
      }
    }
    const resolvedSid: string = KernelNativeBridge.resolveSidToken(roomHandle, roomExt, trackSid);
    if (resolvedSid.length === 0) {
      done(15, 'local_track_not_found');
      return;
    }
    const rc: number = mod.roomSetLocalTrackMutedAsync(roomExt, resolvedSid, muted, done);
    KernelNativeBridge.assertStatus('roomSetLocalTrackMutedAsync', rc);
  }

  public static roomSetTrackMutedAsync(
    roomHandle: number,
    trackSid: string,
    muted: boolean
  ): Promise<number> {
    return new Promise<number>((resolve, reject) => {
      try {
        KernelNativeBridge.roomSetTrackMuted(
          roomHandle,
          trackSid,
          muted,
          (status: number, _detail: string): void => {
            resolve(status);
          }
        );
      } catch (err) {
        reject(err as Error);
      }
    });
  }

  public static roomPublishDataPacket(
    roomHandle: number,
    topic: string,
    payload: ArrayBuffer,
    reliable: boolean,
    destinationIdentities: Array<string>
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishData', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomPublishData')
      .roomPublishData(
        roomExt,
        {
          topic: topic,
          reliable: reliable,
          destinationIdentities: destinationIdentities
        },
        payload
      );
    KernelNativeBridge.assertStatus('roomPublishData', rc);
  }

  public static roomSendTextStream(
    roomHandle: number,
    topic: string,
    text: string,
    destinationIdentities: Array<string>
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSendText', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomSendText');
    let rc: number = 0;
    if (destinationIdentities.length > 0) {
      rc = mod.roomPublishData(
        roomExt,
        {
          topic: topic,
          reliable: true,
          destinationIdentities: destinationIdentities
        },
        text
      );
    } else {
      rc = mod.roomSendText(roomExt, topic, text);
    }
    KernelNativeBridge.assertStatus('roomSendText', rc);
  }

  public static roomSendBinaryStream(
    roomHandle: number,
    topic: string,
    payload: ArrayBuffer,
    _mimeType: string,
    destinationIdentities: Array<string>
  ): void {
    KernelNativeBridge.roomPublishDataPacket(roomHandle, topic, payload, true, destinationIdentities);
  }

  public static roomPrepareCaptionAgent(roomHandle: number): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPrepareCaptionAgent', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomPrepareCaptionAgent')
      .roomPrepareCaptionAgent(roomExt);
    KernelNativeBridge.assertStatus('roomPrepareCaptionAgent', rc);
  }

  public static roomPublishAgentCaptionEx(
    roomHandle: number,
    options: NativeCaptionPublishOptions
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishAgentCaptionEx', roomHandle);
    const segmentId: string =
      options.segmentId !== undefined && options.segmentId.length > 0
        ? options.segmentId
        : `seg_${options.seq}`;
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomPublishAgentCaptionEx')
      .roomPublishAgentCaptionEx(
        roomExt,
        options.speakerIdentity,
        options.trackSid ?? '',
        segmentId,
        options.text,
        options.language,
        options.isFinal,
        options.isTranslated === true,
        options.sourceText ?? '',
        options.sourceLanguage ?? ''
      );
    KernelNativeBridge.assertStatus('roomPublishAgentCaptionEx', rc);
  }

  public static offlineAsrIsBackendAvailable(): boolean {
    return KernelNativeBridge
      .requireNativeModule('offlineAsrIsBackendAvailable')
      .offlineAsrIsBackendAvailable();
  }

  public static offlineAsrCreate(
    modelPath: string,
    language: string,
    onCaption: NativeOfflineAsrCallback
  ): number {
    const ext: Object | null = KernelNativeBridge
      .requireNativeModule('offlineAsrCreate')
      .offlineAsrCreate(modelPath, language, onCaption);
    if (ext === null) {
      return 0;
    }
    return KernelNativeBridge.registerExternalHandle(ext);
  }

  public static async offlineAsrCreateReady(
    modelPath: string,
    language: string,
    onCaption: NativeOfflineAsrCallback
  ): Promise<number> {
    const ext: Object | null = await KernelNativeBridge
      .requireNativeModule('offlineAsrCreateReady')
      .offlineAsrCreateReady(modelPath, language, onCaption);
    return ext === null ? 0 : KernelNativeBridge.registerExternalHandle(ext);
  }

  public static offlineAsrOfferPcm(
    engineHandle: number,
    speaker: string,
    track: string,
    pcm: ArrayBuffer,
    sampleRate: number,
    channels: number
  ): boolean {
    if (engineHandle <= 0) {
      return false;
    }
    const ext: Object | undefined = KernelNativeBridge.handleRegistry.get(engineHandle);
    if (ext === undefined) {
      return false;
    }
    return KernelNativeBridge
      .requireNativeModule('offlineAsrOfferPcm')
      .offlineAsrOfferPcm(ext, speaker, track, pcm, sampleRate, channels);
  }

  public static offlineAsrDestroy(engineHandle: number): void {
    if (engineHandle <= 0) {
      return;
    }
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(engineHandle);
    if (ext !== null) {
      KernelNativeBridge.requireNativeModule('offlineAsrDestroy').offlineAsrDestroy(ext);
    }
  }

  public static viewportVideoBudget(pageSize: number, stageWidth: number, stageHeight: number): number {
    const baseBudget: number = Math.min(stageWidth, stageHeight) >= 600 ? 9 : 4;
    return Math.min(49, Math.max(baseBudget, pageSize));
  }

  public static roomSetViewportMediaPlan(
    roomHandle: number,
    plan: NativeViewportMediaPlan
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSubmitViewportIntent', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomSubmitViewportIntent');
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const resolvedPageSize: number = KernelNativeBridge.normalizeGridPageSize(
      plan.pageSize ?? plan.maxVisibleVideoTiles,
      4
    );
    const stageW: number = Math.max(160, Math.round(plan.stageWidth ?? plan.preferredMaxWidth));
    const stageH: number = Math.max(90, Math.round(plan.stageHeight ?? plan.preferredMaxHeight));
    const isTabletStage: boolean = Math.min(stageW, stageH) >= 600;
    const targetVideoBudget: number = KernelNativeBridge.viewportVideoBudget(resolvedPageSize, stageW, stageH);
    const targetDefaultGridPageSize: number = isTabletStage ? 9 : 4;
    const targetSidebarLimit: number = isTabletStage ? 4 : 3;
    if (rec !== undefined && !rec.remoteMediaPlanConfigured) {
      const cfgRc: number = mod.roomConfigureRemoteMediaPlan(
        roomExt,
        {
          videoBudget: targetVideoBudget,
          defaultGridPageSize: targetDefaultGridPageSize,
          sidebarLimit: targetSidebarLimit,
          coalesceWindowMs: 15
        },
        null
      );
      if (cfgRc === 0) {
        rec.remoteMediaPlanConfigured = true;
        rec.configuredVideoBudget = targetVideoBudget;
        rec.configuredDefaultGridPageSize = targetDefaultGridPageSize;
        rec.configuredSidebarLimit = targetSidebarLimit;
      }
    } else if (
      rec !== undefined &&
      rec.remoteMediaPlanConfigured &&
      (
        rec.configuredVideoBudget !== targetVideoBudget ||
        rec.configuredDefaultGridPageSize !== targetDefaultGridPageSize ||
        rec.configuredSidebarLimit !== targetSidebarLimit
      )
    ) {
      const budgetRc: number = mod.roomUpdateRemoteMediaPlanBudget(
        roomExt,
        {
          videoBudget: targetVideoBudget,
          defaultGridPageSize: targetDefaultGridPageSize,
          sidebarLimit: targetSidebarLimit,
          coalesceWindowMs: 15
        }
      );
      if (budgetRc === 0) {
        rec.configuredVideoBudget = targetVideoBudget;
        rec.configuredDefaultGridPageSize = targetDefaultGridPageSize;
        rec.configuredSidebarLimit = targetSidebarLimit;
      }
    }
    const nextRev: number = rec !== undefined ? (++rec.viewportRevision) : 1;
    const dpr: number = plan.devicePixelRatio !== undefined && Number.isFinite(plan.devicePixelRatio)
      ? Math.max(1.0, Math.min(4.0, plan.devicePixelRatio))
      : 1.0;
    const remoteEnabled: boolean = plan.remoteVideoEnabled !== undefined
      ? plan.remoteVideoEnabled
      : (plan.maxVisibleVideoTiles > 0);
    const windowVis: boolean = plan.windowVisible !== undefined ? plan.windowVisible : true;
    const pinnedLocal: number = plan.pinnedLocalTarget ?? KernelLocalVideoTarget.NONE;
    const intent: RawNapiViewportIntent = {
      viewRevision: nextRev,
      layoutMode: plan.layoutMode ?? KernelVideoLayoutMode.AUTO,
      speakerLayout: 0,
      stageContent: 0,
      page: Math.max(0, Math.floor(plan.page ?? 0)),
      pageSize: resolvedPageSize,
      stageWidth: stageW,
      stageHeight: stageH,
      devicePixelRatio: dpr,
      remoteVideoEnabled: remoteEnabled,
      windowVisible: windowVis,
      minimized: false,
      speakingOnly: false,
      localParticipantPresent: plan.localParticipantPresent ?? true,
      localScreenSharePresent: plan.localScreenSharePresent ?? false,
      pinnedLocalTarget: pinnedLocal
    };
    if (pinnedLocal === KernelLocalVideoTarget.NONE && plan.pinnedIdentity.trim().length > 0) {
      intent.pinned = {
        participantIdentity: plan.pinnedIdentity.trim(),
        publicationSid: '',
        preferredSource: KernelTrackSource.CAMERA
      };
    }
    const shareId: string = (plan.shareParticipantIdentity ?? '').trim();
    const shareSid: string = (plan.shareTrackSid ?? '').trim();
    if (shareId.length > 0 && shareSid.length > 0) {
      intent.selectedShare = {
        participantIdentity: shareId,
        publicationSid: shareSid,
        preferredSource: KernelTrackSource.SCREEN_SHARE
      };
    }
    const detId: string = (plan.detachedShareParticipantIdentity ?? '').trim();
    const detSid: string = (plan.detachedShareTrackSid ?? '').trim();
    if (plan.detachedShareActive === true && remoteEnabled && windowVis && detId.length > 0 && detSid.length > 0) {
      intent.detachedShare = {
        active: true,
        visible: true,
        minimized: false,
        width: Math.max(160, Math.round(plan.detachedShareWidth ?? stageW)),
        height: Math.max(90, Math.round(plan.detachedShareHeight ?? stageH)),
        devicePixelRatio: dpr,
        track: {
          participantIdentity: detId,
          publicationSid: detSid,
          preferredSource: KernelTrackSource.SCREEN_SHARE
        }
      };
    }
    const rc: number = mod.roomSubmitViewportIntent(roomExt, intent);
    if (rc !== 0 && rc !== 2 && rc !== 6) {
      KernelNativeBridge.assertStatus('roomSubmitViewportIntent', rc);
    }
  }

  public static roomSetRemoteParticipantSubscribed(
    _roomHandle: number,
    _participantIdentity: string,
    _subscribed: boolean
  ): void {
    // Subscription control is unified inside native roomSubmitViewportIntent policy on OHOS.
  }

  public static async roomGetQosStats(roomHandle: number, isCurrent: () => boolean): Promise<NativeQosStats | null> {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetStatsSnapshot', roomHandle);
    const res: RawNapiRoomStatsResult = await KernelNativeBridge
      .requireNativeModule('roomGetStatsSnapshot')
      .roomGetStatsSnapshot(roomExt);
    if (!isCurrent()) return null;
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    if (rec === undefined) throw new Error('Room retired');
    KernelNativeBridge.syncRoomParticipants(rec);
    if (res.status !== 0 || res.stats === null) {
      return null;
    }
    const s: RawNapiRoomStats = res.stats;
    const w: number = s.videoRecvWidth > 0 ? s.videoRecvWidth : s.videoSendWidth;
    const h: number = s.videoRecvHeight > 0 ? s.videoRecvHeight : s.videoSendHeight;
    const rttMs: number = Number.isFinite(s.rttMs) && s.rttMs >= 0 ? Number(s.rttMs.toFixed(1)) : -1;
    const jitterMs: number = Number.isFinite(s.jitterMs) && s.jitterMs >= 0 ? Number(s.jitterMs.toFixed(1)) : -1;
    const packetLossPct: number = Number.isFinite(s.packetLossPercent) && s.packetLossPercent >= 0
      ? Number(s.packetLossPercent.toFixed(2)) : -1;
    const availSendKbps: number =
      Number.isFinite(s.availableOutgoingBitrateBps) && s.availableOutgoingBitrateBps >= 0
        ? Math.round(s.availableOutgoingBitrateBps / 1000) : -1;
    const tier: number = s.windowReady === true ? (s.qualityTier ?? -1) : -1;
    return {
      timestampMs: s.timestampMs,
      nativeTimestampMs: s.nativeTimestampMs,
      monotonicSampledMs: s.monotonicSampledMs,
      statsCachedReport: s.statsCachedReport,
      windowReady: s.windowReady,
      rttMs: rttMs,
      jitterMs: jitterMs,
      packetLossPct: packetLossPct,
      windowPacketLossPercent: s.windowPacketLossPercent,
      totalBytesSent: s.totalBytesSent,
      totalBytesReceived: s.totalBytesReceived,
      uplinkKbps: s.uplinkKbps,
      downlinkKbps: s.downlinkKbps,
      availableSendBitrateKbps: availSendKbps,
      encodeFps: Math.round(s.videoSendFps),
      decodeFps: Math.round(s.videoRecvFps),
      frameWidth: w,
      frameHeight: h,
      qualityTier: tier,
      inboundPacketsReceived: s.inboundPacketsReceived,
      inboundPacketsLost: s.inboundPacketsLost,
      outboundPacketsSent: s.outboundPacketsSent,
      retransmittedPacketsSent: s.retransmittedPacketsSent,
      videoSendWidth: s.videoSendWidth,
      videoSendHeight: s.videoSendHeight,
      videoRecvWidth: s.videoRecvWidth,
      videoRecvHeight: s.videoRecvHeight,
      videoFreezeCount: s.videoFreezeCount,
      videoFramesDropped: s.videoFramesDropped,
      audioJitterBufferDelayMs:
        Number.isFinite(s.audioJitterBufferDelayMs) && s.audioJitterBufferDelayMs >= 0
          ? s.audioJitterBufferDelayMs : -1,
      windowAudioJitterBufferDelayMs: s.windowAudioJitterBufferDelayMs,
      windowAudioConcealmentPercent: s.windowAudioConcealmentPercent,
      pipelineLatencyV2Json: s.pipelineLatencyV2Json,
      audioConcealedSamples: s.audioConcealedSamples,
      audioTotalSamples: s.audioTotalSamples,
      powerEfficientEncoder: s.powerEfficientEncoder,
      powerEfficientDecoder: s.powerEfficientDecoder,
      videoEncoderImpl: s.videoEncoderImpl,
      videoDecoderImpl: s.videoDecoderImpl,
      videoSendCodec: s.videoSendCodec,
      videoRecvCodec: s.videoRecvCodec,
      audioCodec: s.audioCodec,
      qualityLimitationReason: s.qualityLimitationReason,
      transportProtocol: s.transportProtocol,
      peerConnectionCount: s.peerConnectionCount,
      successfulPeerConnectionCount: s.successfulPeerConnectionCount
    };
  }

  public static roomE2eeSetEnabled(roomHandle: number, enabled: boolean): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomE2eeEnable', roomHandle);
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const keyBytes: ArrayBuffer | undefined =
      enabled && rec !== undefined && rec.lastSharedKey.byteLength > 0 ? rec.lastSharedKey : undefined;
    const keyIdx: number = rec !== undefined ? rec.lastKeyEpoch : 0;
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomE2eeEnable')
      .roomE2eeEnable(roomExt, {
        encryptionType: enabled ? 1 : 0,
        keyIndex: keyIdx,
        keyRingSize: 16,
        sharedKey: keyBytes
      });
    KernelNativeBridge.assertStatus('roomE2eeEnable', rc);
    if (rec !== undefined) {
      rec.e2eeEnabled = enabled;
    }
  }

  public static roomE2eeSetSharedKey(
    roomHandle: number,
    keyBytes: ArrayBuffer,
    keyEpoch: number
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomE2eeSetSharedKey', roomHandle);
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    if (rec !== undefined) {
      KernelNativeBridge.zeroArrayBuffer(rec.lastSharedKey);
      rec.lastSharedKey = keyBytes.slice(0);
      rec.lastKeyEpoch = keyEpoch;
      if (!rec.e2eeEnabled) {
        // C++ cohavora_room_e2ee_set_shared_key requires EnableE2ee first; roomE2eeEnable will install lastSharedKey.
        return;
      }
    }
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomE2eeSetSharedKey')
      .roomE2eeSetSharedKey(roomExt, keyBytes, keyEpoch);
    KernelNativeBridge.assertStatus('roomE2eeSetSharedKey', rc);
  }

  public static roomE2eeGetStatus(roomHandle: number): NativeE2eeStatus {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomE2eeGetStatus', roomHandle);
    const res: RawNapiE2eeStatusResult = KernelNativeBridge
      .requireNativeModule('roomE2eeGetStatus')
      .roomE2eeGetStatus(roomExt);
    KernelNativeBridge.assertStatus('roomE2eeGetStatus', res.status);
    const es = res.e2eeStatus;
    if (es === null) {
      return {
        enabled: false,
        backendAvailable: false,
        encryptionType: 0,
        policyRevision: 0,
        keyEpoch: 0,
        keyFingerprint: '',
        protectedTrackCount: 0,
        activeTrackCount: 0
      };
    }
    return {
      enabled: es.enabled,
      backendAvailable: es.backendAvailable,
      encryptionType: es.encryptionType,
      policyRevision: es.policyRevision,
      keyEpoch: es.installEpoch,
      keyFingerprint: `rev:${es.policyRevision}/tracks:${es.protectedTrackCount}/${es.activeTrackCount}`,
      protectedTrackCount: es.protectedTrackCount,
      activeTrackCount: es.activeTrackCount
    };
  }

  public static roomE2eeRequestRecovery(roomHandle: number): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomE2eeRecoverSharedKey', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomE2eeRecoverSharedKey');
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    if (rec === undefined || rec.lastSharedKey.byteLength === 0) {
      return;
    }
    const genRes = mod.roomGetSessionGeneration(roomExt);
    if (genRes.status !== 0 || genRes.generation <= 0) {
      return;
    }
    const rc: number = mod.roomE2eeRecoverSharedKey(roomExt, rec.lastSharedKey, genRes.generation);
    KernelNativeBridge.assertStatus('roomE2eeRecoverSharedKey', rc);
  }

  public static roomE2eeRatchetSharedKey(roomHandle: number, keyIndex: number): NativeE2eeRatchetResult {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomE2eeRatchetSharedKey', roomHandle);
    const res = KernelNativeBridge
      .requireNativeModule('roomE2eeRatchetSharedKey')
      .roomE2eeRatchetSharedKey(roomExt, keyIndex);
    KernelNativeBridge.assertStatus('roomE2eeRatchetSharedKey', res.status);
    let copied: ArrayBuffer | null = null;
    if (res.key !== null && res.key.byteLength > 0) {
      copied = KernelNativeBridge.copyUint8ToArrayBuffer(res.key);
      const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
      if (rec !== undefined) {
        KernelNativeBridge.zeroArrayBuffer(rec.lastSharedKey);
        rec.lastSharedKey = copied.slice(0);
        rec.lastKeyEpoch = keyIndex;
      }
      res.key.fill(0);
    }
    return { status: res.status, key: copied };
  }

  public static roomE2eeZeroSharedKey(roomHandle: number): void {
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    if (rec !== undefined && rec.lastSharedKey.byteLength > 0) {
      KernelNativeBridge.zeroArrayBuffer(rec.lastSharedKey);
      rec.lastSharedKey = new ArrayBuffer(0);
      rec.lastKeyEpoch = 0;
    }
  }

  private static zeroArrayBuffer(buf: ArrayBuffer): void {
    if (buf.byteLength > 0) {
      new Uint8Array(buf).fill(0);
    }
  }

  public static createInviteKey(roomHandle: number, localKey: Uint8Array | null = null): number {
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('createInviteKey');
    const roomExt: Object | null = roomHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('createInviteKey', roomHandle)
      : null;
    const keyExt: Object | null = mod.createInviteKey(roomExt, localKey);
    if (keyExt === null) {
      return 0;
    }
    return KernelNativeBridge.registerExternalHandle(keyExt);
  }

  public static destroyInviteKey(keyHandle: number): void {
    if (keyHandle <= 0) {
      return;
    }
    const keyExt: Object | null = KernelNativeBridge.releaseExternalHandle(keyHandle);
    if (keyExt !== null) {
      KernelNativeBridge.requireNativeModule('destroyInviteKey').destroyInviteKey(keyExt);
    }
  }

  public static inviteKeyRoomSid(keyHandle: number): string {
    if (keyHandle <= 0) {
      return '';
    }
    const keyExt: Object = KernelNativeBridge.resolveExternalHandle('inviteKeyRoomSid', keyHandle);
    return KernelNativeBridge.requireNativeModule('inviteKeyRoomSid').inviteKeyRoomSid(keyExt) ?? '';
  }

  public static inviteKeyMessage(keyHandle: number): Uint8Array | null {
    if (keyHandle <= 0) {
      return null;
    }
    const keyExt: Object = KernelNativeBridge.resolveExternalHandle('inviteKeyMessage', keyHandle);
    return KernelNativeBridge.requireNativeModule('inviteKeyMessage').inviteKeyMessage(keyExt);
  }

  public static inviteKeyRespond(
    keyHandle: number,
    fields: Array<string>,
    peer: Uint8Array,
    peerProof: Uint8Array | null
  ): Uint8Array | null {
    if (keyHandle <= 0) {
      return null;
    }
    const keyExt: Object = KernelNativeBridge.resolveExternalHandle('inviteKeyRespond', keyHandle);
    return KernelNativeBridge
      .requireNativeModule('inviteKeyRespond')
      .inviteKeyRespond(keyExt, fields, peer, peerProof);
  }

  public static inviteKeyVerify(
    keyHandle: number,
    fields: Array<string>,
    confirmation: Uint8Array
  ): boolean {
    if (keyHandle <= 0) {
      return false;
    }
    const keyExt: Object = KernelNativeBridge.resolveExternalHandle('inviteKeyVerify', keyHandle);
    return KernelNativeBridge
      .requireNativeModule('inviteKeyVerify')
      .inviteKeyVerify(keyExt, fields, confirmation);
  }

  public static roomGetSessionGeneration(roomHandle: number): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetSessionGeneration', roomHandle);
    const res = KernelNativeBridge
      .requireNativeModule('roomGetSessionGeneration')
      .roomGetSessionGeneration(roomExt);
    KernelNativeBridge.assertStatus('roomGetSessionGeneration', res.status);
    return res.generation;
  }

  public static roomGetSid(roomHandle: number): string {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetSid', roomHandle);
    const res = KernelNativeBridge.requireNativeModule('roomGetSid').roomGetSid(roomExt);
    return res.status === 0 ? res.sid : '';
  }

  public static roomGetMetadata(roomHandle: number): string {
    if (roomHandle <= 0 || !KernelNativeBridge.handleRegistry.has(roomHandle)) {
      return '';
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetMetadata', roomHandle);
    const res = KernelNativeBridge.requireNativeModule('roomGetMetadata').roomGetMetadata(roomExt);
    return res.status === 0 ? res.metadata : '';
  }

  public static roomGetReliableBufferedAmount(roomHandle: number): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetReliableBufferedAmount', roomHandle);
    const res = KernelNativeBridge
      .requireNativeModule('roomGetReliableBufferedAmount')
      .roomGetReliableBufferedAmount(roomExt);
    KernelNativeBridge.assertStatus('roomGetReliableBufferedAmount', res.status);
    return res.bytes;
  }

  public static roomSetFrameTraceConfig(roomHandle: number, config: NativeFrameTraceConfig): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetFrameTraceConfig', roomHandle);
    const rawCfg: RawNapiFrameTraceConfig = {
      mode: config.mode,
      sampleIntervalMs: config.sampleIntervalMs,
      diagnosticDurationMs: config.diagnosticDurationMs,
      maxBytesPerSec: config.maxBytesPerSec,
      sfuTrailerStripVerified: config.sfuTrailerStripVerified,
      targetTrackSids: config.targetTrackSids
    };
    return KernelNativeBridge
      .requireNativeModule('roomSetFrameTraceConfig')
      .roomSetFrameTraceConfig(roomExt, rawCfg);
  }

  public static roomGetFrameTraceSnapshot(roomHandle: number): string | null {
    if (roomHandle <= 0 || !KernelNativeBridge.handleRegistry.has(roomHandle)) {
      return null;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetFrameTraceSnapshot', roomHandle);
    const res: RawNapiFrameTraceSnapshotResult = KernelNativeBridge
      .requireNativeModule('roomGetFrameTraceSnapshot')
      .roomGetFrameTraceSnapshot(roomExt);
    return res.status === 0 && res.json.length > 0 ? res.json : null;
  }

  public static roomReportFramePresentation(roomHandle: number, report: NativeFramePresentationReport): number {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomReportFramePresentation', roomHandle);
    const rawReport: RawNapiFramePresentationReport = {
      frameId: report.frameId,
      status: report.status,
      source: report.source,
      presentId: report.presentId,
      presentRefreshCount: report.presentRefreshCount,
      syncRefreshCount: report.syncRefreshCount,
      presentedAtSteadyUs: report.presentedAtSteadyUs,
      trackSid: report.trackSid
    };
    return KernelNativeBridge
      .requireNativeModule('roomReportFramePresentation')
      .roomReportFramePresentation(roomExt, rawReport);
  }

  public static roomSetAudioOutputMuted(roomHandle: number, muted: boolean): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSetAudioOutputMuted', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomSetAudioOutputMuted')
      .roomSetAudioOutputMuted(roomExt, muted);
    KernelNativeBridge.assertStatus('roomSetAudioOutputMuted', rc);
  }

  public static roomIsAudioOutputMuted(roomHandle: number): boolean {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomIsAudioOutputMuted', roomHandle);
    const res = KernelNativeBridge
      .requireNativeModule('roomIsAudioOutputMuted')
      .roomIsAudioOutputMuted(roomExt);
    KernelNativeBridge.assertStatus('roomIsAudioOutputMuted', res.status);
    return res.muted;
  }

  public static videoSourceMuteOnReconnect(videoSourceHandle: number): void {
    if (videoSourceHandle <= 0 || !KernelNativeBridge.handleRegistry.has(videoSourceHandle)) {
      return;
    }
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoSourceMuteOnReconnect', videoSourceHandle);
    KernelNativeBridge.requireNativeModule('videoSourceMuteOnReconnect').videoSourceMuteOnReconnect(srcExt);
  }

  public static audioSourceMuteOnReconnect(audioSourceHandle: number): void {
    if (audioSourceHandle <= 0 || !KernelNativeBridge.handleRegistry.has(audioSourceHandle)) {
      return;
    }
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('audioSourceMuteOnReconnect', audioSourceHandle);
    KernelNativeBridge.requireNativeModule('audioSourceMuteOnReconnect').audioSourceMuteOnReconnect(srcExt);
  }

  public static roomPublishDataTrackAsync(roomHandle: number, name: string): Promise<number> {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishDataTrackAsync', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomPublishDataTrackAsync');
    return new Promise<number>((resolve, reject) => {
      const rc: number = mod.roomPublishDataTrackAsync(
        roomExt,
        name,
        (status: number, dataTrack: Object | null, detail: string): void => {
          if (status === 0 && dataTrack !== null) {
            resolve(KernelNativeBridge.registerExternalHandle(dataTrack));
          } else {
            reject(new CohavoraNativeAbiError('roomPublishDataTrackAsync', detail, status));
          }
        }
      );
      if (rc !== 0) {
        reject(new CohavoraNativeAbiError('roomPublishDataTrackAsync', 'Failed to start publish.', rc));
      }
    });
  }

  public static dataTrackTryPush(
    trackHandle: number,
    payload: ArrayBuffer,
    hasTimestamp: boolean = false,
    timestampUs: number = 0
  ): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('dataTrackTryPush', trackHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('dataTrackTryPush')
      .dataTrackTryPush(ext, payload, hasTimestamp, timestampUs);
    KernelNativeBridge.assertStatus('dataTrackTryPush', rc);
  }

  public static dataTrackSid(trackHandle: number): string {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('dataTrackSid', trackHandle);
    const res = KernelNativeBridge.requireNativeModule('dataTrackSid').dataTrackSid(ext);
    KernelNativeBridge.assertStatus('dataTrackSid', res.status);
    return res.sid;
  }

  public static dataTrackUnpublish(trackHandle: number): void {
    if (trackHandle <= 0 || !KernelNativeBridge.handleRegistry.has(trackHandle)) {
      return;
    }
    const ext: Object = KernelNativeBridge.resolveExternalHandle('dataTrackUnpublish', trackHandle);
    KernelNativeBridge.requireNativeModule('dataTrackUnpublish').dataTrackUnpublish(ext);
  }

  public static dataTrackDestroy(trackHandle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(trackHandle);
    if (ext !== null) {
      KernelNativeBridge.requireNativeModule('dataTrackDestroy').dataTrackDestroy(ext);
    }
  }

  public static roomSubscribeDataTrackAsync(
    roomHandle: number,
    trackSid: string,
    options: NativeDataTrackSubscribeOptions = {},
    onFrame?: (
      participantIdentity: string,
      trackSid: string,
      payload: ArrayBuffer,
      hasTimestamp: boolean,
      timestampUs: number,
      participantSid: string,
      subscriptionId: bigint
    ) => void,
    onClosed?: (trackSid: string, status: number, detail: string, participantIdentity: string,
      participantSid: string, subscriptionId: bigint) => void
  ): Promise<number> {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomSubscribeDataTrackAsync', roomHandle);
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomSubscribeDataTrackAsync');
    const rawOpts: RawNapiDataTrackSubscribeOptions = {
      bufferSize: options.bufferSize,
      targetFps: options.targetFps,
      maxPartialFrames: options.maxPartialFrames
    };
    return new Promise<number>((resolve, reject) => {
      let handle: number = 0;
      const roomAlive = (): boolean => rec !== undefined && KernelNativeBridge.roomRecords.get(roomHandle) === rec;
      // Recovery can rebind both the track SID and subscription ID on the
      // original handle. Native owns that binding. EOS only needs its exact ID.
      const matches = (id: bigint, frame: boolean): boolean => {
        if (!roomAlive() || !id || handle <= 0) return false;
        const ext = KernelNativeBridge.handleRegistry.get(handle);
        return ext !== undefined && (!frame || mod.remoteDataTrackIsCurrent(ext)) &&
          mod.remoteDataTrackSubscriptionId(ext) === id;
      };
      const rc: number = mod.roomSubscribeDataTrackAsync(
        roomExt,
        trackSid,
        rawOpts,
        (
          participantIdentity: string,
          sid: string,
          payload: Uint8Array,
          hasTimestamp: boolean,
          timestampUs: number,
          participantSid: string,
          subscriptionId: bigint
        ): void => {
          if (!sid || !matches(subscriptionId, true) ||
            !KernelNativeBridge.roomHasRemoteParticipant(roomHandle, participantIdentity, participantSid)) return;
          const copyBuf: ArrayBuffer = KernelNativeBridge.copyUint8ToArrayBuffer(payload);
          if (onFrame !== undefined) {
            onFrame(participantIdentity, sid, copyBuf, hasTimestamp, timestampUs, participantSid, subscriptionId);
            if (!matches(subscriptionId, true)) return;
          }
          rec?.callbacks.onRemoteDataTrackFrame?.(
            participantIdentity,
            sid,
            copyBuf,
            hasTimestamp,
            timestampUs,
            participantSid,
            subscriptionId
          );
        },
        (sid: string, status: number, detail: string, identity: string,
          participantSid: string, subscriptionId: bigint): void => {
          if (!matches(subscriptionId, false)) return;
          if (onClosed !== undefined) {
            onClosed(sid, status, detail, identity, participantSid, subscriptionId);
            if (!matches(subscriptionId, false)) return;
          }
          rec?.callbacks.onRemoteDataTrackClosed?.(sid, status, detail, identity, participantSid, subscriptionId);
        },
        (status: number, stream: Object | null, detail: string): void => {
          if (status !== 0 || stream === null || !roomAlive()) {
            reject(new CohavoraNativeAbiError('roomSubscribeDataTrackAsync',
              status === 0 ? 'Subscription retired before handoff.' : detail, status === 0 ? 7 : status));
            if (stream !== null) mod.remoteDataTrackDestroy(stream);
            return;
          }
          handle = KernelNativeBridge.registerExternalHandle(stream);
          KernelNativeBridge.dataStreamRooms.set(handle, roomHandle);
          resolve(handle);
        }
      );
      if (rc !== 0) {
        reject(new CohavoraNativeAbiError('roomSubscribeDataTrackAsync', 'Failed to subscribe data track.', rc));
      }
    });
  }

  public static remoteDataTrackSubscriptionId(streamHandle: number): bigint {
    const stream = KernelNativeBridge.handleRegistry.get(streamHandle);
    if (stream === undefined) return BigInt(0);
    return KernelNativeBridge.requireNativeModule('remoteDataTrackSubscriptionId').remoteDataTrackSubscriptionId(stream);
  }

  public static remoteDataTrackIsCurrent(streamHandle: number): boolean {
    const stream = KernelNativeBridge.handleRegistry.get(streamHandle);
    return stream !== undefined && KernelNativeBridge.requireNativeModule('remoteDataTrackIsCurrent')
      .remoteDataTrackIsCurrent(stream);
  }

  public static remoteDataTrackSetPipelineOptions(streamHandle: number, maxPartialFrames: number): void {
    const ext: Object = KernelNativeBridge.resolveExternalHandle('remoteDataTrackSetPipelineOptions', streamHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('remoteDataTrackSetPipelineOptions')
      .remoteDataTrackSetPipelineOptions(ext, maxPartialFrames);
    KernelNativeBridge.assertStatus('remoteDataTrackSetPipelineOptions', rc);
  }

  public static remoteDataTrackClose(streamHandle: number): void {
    if (streamHandle <= 0 || !KernelNativeBridge.handleRegistry.has(streamHandle)) {
      return;
    }
    const ext: Object = KernelNativeBridge.resolveExternalHandle('remoteDataTrackClose', streamHandle);
    KernelNativeBridge.requireNativeModule('remoteDataTrackClose').remoteDataTrackClose(ext);
  }

  public static remoteDataTrackDestroy(streamHandle: number): void {
    KernelNativeBridge.dataStreamRooms.delete(streamHandle);
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(streamHandle);
    if (ext !== null) {
      KernelNativeBridge.requireNativeModule('remoteDataTrackDestroy').remoteDataTrackDestroy(ext);
    }
  }

  public static roomRegisterRpcMethod(
    roomHandle: number,
    method: string,
    handler: (inv: NativeRpcInvocation) => NativeRpcReturnValue | string | undefined
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomRegisterRpcMethod', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomRegisterRpcMethod')
      .roomRegisterRpcMethod(roomExt, method, handler);
    KernelNativeBridge.assertStatus('roomRegisterRpcMethod', rc);
  }

  public static roomUnregisterRpcMethod(roomHandle: number, method: string): void {
    if (roomHandle <= 0 || !KernelNativeBridge.handleRegistry.has(roomHandle)) {
      return;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomUnregisterRpcMethod', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomUnregisterRpcMethod')
      .roomUnregisterRpcMethod(roomExt, method);
    KernelNativeBridge.assertStatus('roomUnregisterRpcMethod', rc);
  }

  public static roomPerformRpcAsync(
    roomHandle: number,
    destinationIdentity: string,
    method: string,
    payload: string,
    responseTimeoutMs: number = 5000
  ): Promise<NativeRpcCallResult> {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPerformRpcAsync', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomPerformRpcAsync');
    return new Promise<NativeRpcCallResult>((resolve, reject) => {
      const rc: number = mod.roomPerformRpcAsync(
        roomExt,
        destinationIdentity,
        method,
        payload,
        responseTimeoutMs,
        (
          status: number,
          rpcErrorCode: number,
          respPayload: string,
          detail: string,
          errorData: string
        ): void => {
          resolve({
            status: status,
            rpcErrorCode: rpcErrorCode,
            payload: respPayload,
            detail: detail,
            errorData: errorData
          });
        }
      );
      if (rc !== 0) {
        reject(new CohavoraNativeAbiError('roomPerformRpcAsync', 'Failed to invoke RPC.', rc));
      }
    });
  }

  public static roomWhiteboardSetLocked(roomHandle: number, locked: boolean): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSetLocked', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomWhiteboardSetLocked')
      .roomWhiteboardSetLocked(roomExt, locked);
    KernelNativeBridge.assertStatus('roomWhiteboardSetLocked', rc);
  }

  public static roomWhiteboardSetWritersOpen(roomHandle: number, open: boolean): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSetWritersOpen', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomWhiteboardSetWritersOpen')
      .roomWhiteboardSetWritersOpen(roomExt, open);
    KernelNativeBridge.assertStatus('roomWhiteboardSetWritersOpen', rc);
  }

  public static roomGetRemoteMediaPlanStatus(roomHandle: number): Object {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetRemoteMediaPlanStatus', roomHandle);
    return KernelNativeBridge
      .requireNativeModule('roomGetRemoteMediaPlanStatus')
      .roomGetRemoteMediaPlanStatus(roomExt);
  }

  public static videoSourceCreate(config: NativeVideoSourceConfig): number {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    const runtimeExt: Object = KernelNativeBridge.resolveExternalHandle('videoSourceCreate.rt', runtimeHandle);
    const res: RawNapiSourceCreateResult = KernelNativeBridge
      .requireNativeModule('videoSourceCreate')
      .videoSourceCreate(runtimeExt, config.width, config.height);
    KernelNativeBridge.assertStatus('videoSourceCreate', res.status);
    if (res.source === null) {
      throw new CohavoraNativeAbiError('videoSourceCreate', 'Native video source was null.', res.status);
    }
    return KernelNativeBridge.registerExternalHandle(res.source);
  }

  public static videoSourceDestroy(sourceHandle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(sourceHandle);
    if (ext !== null) {
      KernelNativeBridge.markSourceDestroyedInRooms(sourceHandle);
      KernelNativeBridge.requireNativeModule('videoSourceDestroy').videoSourceDestroy(ext);
    }
  }

  public static videoSourcePushRgba(
    sourceHandle: number,
    buffer: ArrayBuffer,
    width: number,
    height: number,
    strideBytes: number,
    timestampUs: number,
    rotationDeg: number
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoSourcePushFrame', sourceHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('videoSourcePushFrame')
      .videoSourcePushFrame(srcExt, {
        pixelFormat: C_PIXEL_FORMAT_RGBA,
        width: width,
        height: height,
        rotationDegrees: rotationDeg,
        timestampUs: timestampUs,
        planes: [
          {
            data: buffer,
            strideBytes: strideBytes,
            widthSamples: width,
            heightSamples: height
          }
        ]
      });
    KernelNativeBridge.assertStatus('videoSourcePushRgba', rc);
  }

  public static videoSourcePushNv21OrI420(
    sourceHandle: number,
    buffer: ArrayBuffer,
    width: number,
    height: number,
    format: number,
    timestampUs: number,
    rotationDeg: number
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoSourcePushFrame', sourceHandle);
    const cFormat: number = format === KernelVideoFormat.I420 ? C_PIXEL_FORMAT_I420 : C_PIXEL_FORMAT_NV12;
    const planes: Array<RawNapiVideoPlane> = [];
    const ySize: number = width * height;
    if (cFormat === C_PIXEL_FORMAT_I420 && buffer.byteLength >= ySize + (ySize / 2)) {
      const chromaW: number = Math.max(1, Math.floor((width + 1) / 2));
      const chromaH: number = Math.max(1, Math.floor((height + 1) / 2));
      const uvSize: number = chromaW * chromaH;
      planes.push({
        data: new Uint8Array(buffer, 0, ySize),
        strideBytes: width,
        widthSamples: width,
        heightSamples: height
      });
      planes.push({
        data: new Uint8Array(buffer, ySize, uvSize),
        strideBytes: chromaW,
        widthSamples: chromaW,
        heightSamples: chromaH
      });
      planes.push({
        data: new Uint8Array(buffer, ySize + uvSize, uvSize),
        strideBytes: chromaW,
        widthSamples: chromaW,
        heightSamples: chromaH
      });
    } else if (buffer.byteLength >= ySize) {
      const uvW: number = Math.max(1, Math.floor((width + 1) / 2));
      const uvH: number = Math.max(1, Math.floor((height + 1) / 2));
      const uvNeed: number = uvW * uvH * 2;
      let uvSlice: ArrayBuffer | Uint8Array;
      if (buffer.byteLength >= ySize + uvNeed) {
        uvSlice = new Uint8Array(buffer, ySize, uvNeed);
      } else {
        const padded: ArrayBuffer = new ArrayBuffer(uvNeed);
        new Uint8Array(padded).fill(128);
        uvSlice = padded;
      }
      planes.push({
        data: new Uint8Array(buffer, 0, ySize),
        strideBytes: width,
        widthSamples: width,
        heightSamples: height
      });
      planes.push({ data: uvSlice, strideBytes: uvW * 2, widthSamples: uvW, heightSamples: uvH });
    } else {
      return;
    }
    const rc: number = KernelNativeBridge
      .requireNativeModule('videoSourcePushFrame')
      .videoSourcePushFrame(srcExt, {
        pixelFormat: cFormat,
        width: width,
        height: height,
        rotationDegrees: rotationDeg,
        timestampUs: timestampUs,
        planes: planes
      });
    KernelNativeBridge.assertStatus('videoSourcePushNv21OrI420', rc);
  }

  public static videoSourcePushFrame(
    sourceHandle: number,
    pixelFormat: number,
    width: number,
    height: number,
    planes: Array<NativeCpuVideoPlane>,
    rotationDeg: number = 0,
    timestampUs: number = 0
  ): void {
    KernelNativeBridge.videoSourcePushFrameWithMetadata(
      sourceHandle, pixelFormat, width, height, planes, rotationDeg, timestampUs, null);
  }

  public static videoSourcePushFrameWithMetadata(
    sourceHandle: number,
    pixelFormat: number,
    width: number,
    height: number,
    planes: Array<NativeCpuVideoPlane>,
    rotationDeg: number = 0,
    timestampUs: number = 0,
    metadata: NativeVideoFrameMetadataInput | null = null
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoSourcePushFrame', sourceHandle);
    let cFormat: number = C_PIXEL_FORMAT_RGBA;
    if (pixelFormat === KernelVideoFormat.BGRA8888) {
      cFormat = C_PIXEL_FORMAT_BGRA;
    } else if (pixelFormat === KernelVideoFormat.NV21) {
      cFormat = C_PIXEL_FORMAT_NV12;
    } else if (pixelFormat === KernelVideoFormat.I420) {
      cFormat = C_PIXEL_FORMAT_I420;
    }
    const rawPlanes: Array<RawNapiVideoPlane> = [];
    for (let i: number = 0; i < planes.length; i++) {
      rawPlanes.push({
        data: planes[i].data,
        strideBytes: planes[i].strideBytes,
        widthSamples: planes[i].widthSamples,
        heightSamples: planes[i].heightSamples
      });
    }
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('videoSourcePushFrameWithMetadata');
    const rc: number = metadata !== null
      ? mod.videoSourcePushFrameWithMetadata(
          srcExt,
          {
            pixelFormat: cFormat,
            width: width,
            height: height,
            rotationDegrees: rotationDeg,
            timestampUs: timestampUs,
            planes: rawPlanes
          },
          {
            hasUserTimestampUs: metadata.hasUserTimestampUs,
            userTimestampUs: metadata.userTimestampUs,
            hasFrameId: metadata.hasFrameId,
            frameId: metadata.frameId,
            userData: metadata.userData
          }
        )
      : mod.videoSourcePushFrame(srcExt, {
          pixelFormat: cFormat,
          width: width,
          height: height,
          rotationDegrees: rotationDeg,
          timestampUs: timestampUs,
          planes: rawPlanes
        });
    KernelNativeBridge.assertStatus('videoSourcePushFrame', rc);
  }

  public static getVideoFrameMetadata(frameHandle: number): NativeVideoFrameMetadata | null {
    const frameExt: Object = KernelNativeBridge.resolveExternalHandle('videoFrameGetMetadata', frameHandle);
    const raw: RawNapiVideoFrameMetadata | null = KernelNativeBridge
      .requireNativeModule('videoFrameGetMetadata')
      .videoFrameGetMetadata(frameExt);
    if (raw === null) {
      return null;
    }
    return {
      hasUserTimestampUs: raw.hasUserTimestampUs,
      userTimestampUs: raw.userTimestampUs,
      hasFrameId: raw.hasFrameId,
      frameId: raw.frameId,
      userData: raw.userData
    };
  }

  public static createEncodedVideoSource(width: number, height: number, codec: string): number {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    const runtimeExt: Object = KernelNativeBridge.resolveExternalHandle('encodedVideoSourceCreate.rt', runtimeHandle);
    const res: RawNapiSourceCreateResult = KernelNativeBridge
      .requireNativeModule('encodedVideoSourceCreate')
      .encodedVideoSourceCreate(runtimeExt, width, height, codec);
    KernelNativeBridge.assertStatus('encodedVideoSourceCreate', res.status);
    if (res.source === null) {
      throw new CohavoraNativeAbiError('encodedVideoSourceCreate', 'Native encoded source was null.', res.status);
    }
    return KernelNativeBridge.registerExternalHandle(res.source);
  }

  public static pushEncodedVideoPacket(sourceHandle: number, packet: NativeEncodedVideoPacket): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('encodedVideoSourcePush', sourceHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('encodedVideoSourcePush')
      .encodedVideoSourcePush(srcExt, {
        data: packet.data,
        timestampUs: packet.timestampUs,
        rtpTimestamp: packet.rtpTimestamp,
        isKeyFrame: packet.isKeyFrame,
        encodedWidth: packet.encodedWidth,
        encodedHeight: packet.encodedHeight,
        rotationDegrees: packet.rotationDegrees,
        metadata: packet.metadata === undefined || packet.metadata === null
          ? null
          : {
              hasUserTimestampUs: packet.metadata.hasUserTimestampUs,
              userTimestampUs: packet.metadata.userTimestampUs,
              hasFrameId: packet.metadata.hasFrameId,
              frameId: packet.metadata.frameId,
              userData: packet.metadata.userData
            }
      });
    KernelNativeBridge.assertStatus('encodedVideoSourcePush', rc);
  }

  public static takeEncodedVideoFeedback(sourceHandle: number): NativeEncodedVideoFeedback | null {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('encodedVideoSourceTakeFeedback', sourceHandle);
    const res: RawNapiEncodedVideoFeedbackResult = KernelNativeBridge
      .requireNativeModule('encodedVideoSourceTakeFeedback')
      .encodedVideoSourceTakeFeedback(srcExt);
    if (res.status === 15) {
      return null;
    }
    KernelNativeBridge.assertStatus('encodedVideoSourceTakeFeedback', res.status);
    return res.feedback;
  }

  public static roomPublishDtmf(
    roomHandle: number,
    code: number,
    digit: string | null,
    destinationIdentities?: Array<string>
  ): void {
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomPublishDtmf', roomHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('roomPublishDtmf')
      .roomPublishDtmf(roomExt, code, digit, destinationIdentities);
    KernelNativeBridge.assertStatus('roomPublishDtmf', rc);
  }

  public static createEndpointTokenSource(options: NativeTokenEndpointOptions): number {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    const runtimeExt: Object = KernelNativeBridge.resolveExternalHandle('tokenSourceCreateEndpoint.rt', runtimeHandle);
    const res: RawNapiSourceCreateResult = KernelNativeBridge
      .requireNativeModule('tokenSourceCreateEndpoint')
      .tokenSourceCreateEndpoint(runtimeExt, {
        url: options.url,
        method: options.method,
        headersJson: options.headersJson,
        timeoutMs: options.timeoutMs,
        cacheRefreshMarginS: options.cacheRefreshMarginS,
        allowInsecureTransport: options.allowInsecureTransport
      });
    KernelNativeBridge.assertStatus('tokenSourceCreateEndpoint', res.status);
    if (res.source === null) {
      throw new CohavoraNativeAbiError('tokenSourceCreateEndpoint', 'Native token source was null.', res.status);
    }
    return KernelNativeBridge.registerExternalHandle(res.source);
  }

  public static fetchTokenAsync(
    tokenSourceHandle: number,
    requestOptionsJson: string | null,
    onComplete: (result: NativeTokenFetchResult) => void
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('tokenSourceFetchAsync', tokenSourceHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('tokenSourceFetchAsync')
      .tokenSourceFetchAsync(
        srcExt,
        requestOptionsJson,
        (
          status: number,
          httpStatus: number,
          serverUrl: string,
          participantToken: string,
          participantName: string,
          roomName: string,
          detail: string
        ): void => {
          onComplete({
            status: status,
            httpStatus: httpStatus,
            serverUrl: serverUrl,
            participantToken: participantToken,
            participantName: participantName,
            roomName: roomName,
            detail: detail
          });
        }
      );
    KernelNativeBridge.assertStatus('tokenSourceFetchAsync', rc);
  }

  public static invalidateTokenSource(tokenSourceHandle: number): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('tokenSourceInvalidate', tokenSourceHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('tokenSourceInvalidate')
      .tokenSourceInvalidate(srcExt);
    KernelNativeBridge.assertStatus('tokenSourceInvalidate', rc);
  }

  public static destroyTokenSource(tokenSourceHandle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(tokenSourceHandle);
    if (ext !== null) {
      KernelNativeBridge.requireNativeModule('tokenSourceDestroy').tokenSourceDestroy(ext);
    }
  }

  public static audioSourceCreate(config: NativeAudioSourceConfig): number {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    const runtimeExt: Object = KernelNativeBridge.resolveExternalHandle('audioSourceCreate.rt', runtimeHandle);
    const queueMs: number = Math.max(40, config.frameDurationMs * 5);
    const res: RawNapiSourceCreateResult = KernelNativeBridge
      .requireNativeModule('audioSourceCreate')
      .audioSourceCreate(runtimeExt, config.sampleRate, config.channels, queueMs);
    KernelNativeBridge.assertStatus('audioSourceCreate', res.status);
    if (res.source === null) {
      throw new CohavoraNativeAbiError('audioSourceCreate', 'Native audio source was null.', res.status);
    }
    return KernelNativeBridge.registerExternalHandle(res.source);
  }

  public static audioSourceDestroy(sourceHandle: number): void {
    const ext: Object | null = KernelNativeBridge.releaseExternalHandle(sourceHandle);
    if (ext !== null) {
      KernelNativeBridge.markSourceDestroyedInRooms(sourceHandle);
      KernelNativeBridge.requireNativeModule('audioSourceDestroy').audioSourceDestroy(ext);
    }
  }

  public static audioSourcePushPcm16(
    sourceHandle: number,
    pcmBuffer: ArrayBuffer,
    sampleRate: number,
    channels: number,
    numFrames: number
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('audioSourcePushPcm', sourceHandle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('audioSourcePushPcm')
      .audioSourcePushPcm(srcExt, pcmBuffer, numFrames, sampleRate, channels, 0);
    KernelNativeBridge.assertStatus('audioSourcePushPcm16', rc);
  }

  public static bindXComponentSurface(
    roomHandle: number,
    surfaceId: string,
    participantIdentity: string,
    trackSid: string,
    _trackSource: number,
    isLocalCamera: boolean = false
  ): void {
    const roomExt: Object | null = isLocalCamera || roomHandle <= 0
      ? null
      : KernelNativeBridge.resolveExternalHandle('xcomponentBindTrackTarget', roomHandle);
    KernelNativeBridge
      .requireNativeModule('xcomponentBindTrackTarget')
      .xcomponentBindTrackTarget(surfaceId, roomExt, participantIdentity, trackSid, isLocalCamera);
  }

  public static setXComponentFrameSizeCallback(
    surfaceId: string,
    onSizeChanged: ((width: number, height: number) => void) | null
  ): void {
    KernelNativeBridge
      .requireNativeModule('xcomponentSetFrameSizeCallback')
      .xcomponentSetFrameSizeCallback(surfaceId, onSizeChanged);
  }

  public static submitLocalCameraCpuFrame(
    pixelFormat: number,
    width: number,
    height: number,
    rotationDeg: number,
    timestampUs: number,
    planes: Array<NativeCpuVideoPlane>
  ): boolean {
    const rawPlanes: Array<RawNapiVideoPlane> = [];
    for (let i: number = 0; i < planes.length; i++) {
      rawPlanes.push({
        data: planes[i].data,
        strideBytes: planes[i].strideBytes,
        widthSamples: planes[i].widthSamples,
        heightSamples: planes[i].heightSamples
      });
    }
    return KernelNativeBridge
      .requireNativeModule('xcomponentSubmitLocalCameraCpuFrame')
      .xcomponentSubmitLocalCameraCpuFrame({
        pixelFormat: pixelFormat,
        width: width,
        height: height,
        rotationDegrees: rotationDeg,
        timestampUs: timestampUs,
        planes: rawPlanes
      });
  }

  public static screenCaptureSetPaused(captureHandle: number, paused: boolean): void {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('screenCaptureSetPaused', captureHandle);
    KernelNativeBridge.requireNativeModule('screenCaptureSetPaused').screenCaptureSetPaused(capExt, paused);
  }

  public static cameraCaptureSetDisplayRotation(captureHandle: number, rotationDeg: number): void {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('cameraCaptureSetDisplayRotation', captureHandle);
    KernelNativeBridge
      .requireNativeModule('cameraCaptureSetDisplayRotation')
      .cameraCaptureSetDisplayRotation(capExt, rotationDeg);
  }

  public static cameraCaptureSwitchFacing(captureHandle: number, frontCamera: boolean): boolean {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('cameraCaptureSwitchFacing', captureHandle);
    return KernelNativeBridge
      .requireNativeModule('cameraCaptureSwitchFacing')
      .cameraCaptureSwitchFacing(capExt, frontCamera);
  }

  public static unbindXComponentSurface(_roomHandle: number, surfaceId: string): void {
    KernelNativeBridge
      .requireNativeModule('xcomponentUnbindTrackTarget')
      .xcomponentUnbindTrackTarget(surfaceId);
  }

  public static updateXComponentSurfaceSize(_surfaceId: string, _width: number, _height: number): void {
    // Native OH_NativeXComponent_Callback::OnSurfaceChanged updates surface dimensions directly.
  }

  public static setXComponentRenderOptions(componentId: string, mirrorHorizontal: boolean, fitContain: boolean): void {
    KernelNativeBridge
      .requireNativeModule('xcomponentSetRenderOptions')
      .xcomponentSetRenderOptions(componentId, mirrorHorizontal, fitContain);
  }

  public static unregisterXComponentSurface(componentId: string): void {
    KernelNativeBridge
      .requireNativeModule('xcomponentUnregister')
      .xcomponentUnregister(componentId);
  }

  public static getXComponentRenderMetrics(surfaceId: string): NativeXComponentMetrics {
    const st: RawNapiXComponentStats = KernelNativeBridge
      .requireNativeModule('xcomponentGetStats')
      .xcomponentGetStats(surfaceId);
    return {
      bound: st.surfaceReady,
      activeSurfaces: st.activeSurfaces !== undefined ? st.activeSurfaces : (st.surfaceReady ? 1 : 0),
      renderedFrames: st.framesRendered,
      droppedFrames: st.framesDropped,
      hwFrames: st.hwFrames,
      cpuFrames: st.cpuFrames,
      width: st.width,
      height: st.height,
      lastPtsUs: st.lastRenderDurationUs
    };
  }

  public static getAggregateXComponentRenderMetrics(): NativeXComponentMetrics {
    return KernelNativeBridge.getXComponentRenderMetrics('');
  }

  public static screenCaptureCreate(
    config: RawNapiScreenCaptureConfig,
    videoSourceHandle: number,
    audioSourceHandle: number,
    previewXComponentId: string,
    onState: ((stateCode: number, errorCode: number) => void) | null
  ): number {
    const vExt: Object | null = videoSourceHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('screenCaptureCreate.video', videoSourceHandle)
      : null;
    const aExt: Object | null = audioSourceHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('screenCaptureCreate.audio', audioSourceHandle)
      : null;
    const capExt: Object | null = KernelNativeBridge
      .requireNativeModule('screenCaptureCreate')
      .screenCaptureCreate(config, vExt, aExt, previewXComponentId, onState);
    if (capExt === null) {
      return 0;
    }
    return KernelNativeBridge.registerExternalHandle(capExt);
  }

  public static screenCaptureStart(captureHandle: number): boolean {
    if (captureHandle <= 0) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('screenCaptureStart', captureHandle);
    return KernelNativeBridge.requireNativeModule('screenCaptureStart').screenCaptureStart(capExt);
  }

  public static screenCaptureStop(captureHandle: number): void {
    if (captureHandle <= 0) {
      return;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('screenCaptureStop', captureHandle);
    KernelNativeBridge.requireNativeModule('screenCaptureStop').screenCaptureStop(capExt);
  }

  public static screenCaptureDestroy(captureHandle: number): void {
    if (captureHandle <= 0) {
      return;
    }
    const capExt: Object | null = KernelNativeBridge.releaseExternalHandle(captureHandle);
    if (capExt !== null) {
      KernelNativeBridge.requireNativeModule('screenCaptureDestroy').screenCaptureDestroy(capExt);
    }
  }

  public static screenCapturePresentPicker(captureHandle: number): boolean {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('screenCapturePresentPicker', captureHandle);
    return KernelNativeBridge
      .requireNativeModule('screenCapturePresentPicker')
      .screenCapturePresentPicker(capExt);
  }

  public static screenCaptureUpdateVideoSpec(
    captureHandle: number,
    width: number,
    height: number,
    fps: number
  ): boolean {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle(
      'screenCaptureUpdateVideoSpec',
      captureHandle
    );
    return KernelNativeBridge
      .requireNativeModule('screenCaptureUpdateVideoSpec')
      .screenCaptureUpdateVideoSpec(capExt, width, height, fps);
  }

  public static attachVisualEffect(surfaceId: string, scene: number): number {
    return KernelNativeBridge.requireNativeModule('attachVisualEffect').attachVisualEffect(surfaceId, scene);
  }

  public static configureVisualEffect(id: number, state: number, background: number, accent: number, density: number, mode: number): void {
    KernelNativeBridge.requireNativeModule('configureVisualEffect').configureVisualEffect(id, state, background, accent, density, mode);
  }

  public static touchVisualEffect(id: number, x: number, y: number, active: boolean): void {
    KernelNativeBridge.requireNativeModule('touchVisualEffect').touchVisualEffect(id, x, y, active);
  }

  public static detachVisualEffect(id: number): void {
    KernelNativeBridge.requireNativeModule('detachVisualEffect').detachVisualEffect(id);
  }

  public static visualEffectReady(id: number): boolean {
    return KernelNativeBridge.requireNativeModule('visualEffectReady').visualEffectReady(id);
  }

  private static packThemeValidationResult(res: RawNapiThemeValidationResult): Array<string> {
    return [
      res.ok ? '1' : '0',
      res.errorCode ?? '',
      res.error ?? '',
      res.name ?? '',
      String(res.tonePolicy ?? 0),
      String((res.backgroundRgb ?? 0) >>> 0),
      String(res.meanLuma !== undefined && Number.isFinite(res.meanLuma) ? res.meanLuma : -1)
    ];
  }

  public static validateThemeZip(bytes: Uint8Array): Array<string> {
    const res: RawNapiThemeValidationResult = KernelNativeBridge
      .requireNativeModule('validateThemeZip')
      .validateThemeZip(bytes);
    return KernelNativeBridge.packThemeValidationResult(res);
  }

  public static validateThemeShareCode(code: string): Array<string> {
    const res: RawNapiThemeValidationResult = KernelNativeBridge
      .requireNativeModule('validateThemeShareCode')
      .validateThemeShareCode(code);
    return KernelNativeBridge.packThemeValidationResult(res);
  }

  public static setCustomThemeZip(id: number, bytes: Uint8Array): Array<string> {
    const res: RawNapiThemeValidationResult = KernelNativeBridge
      .requireNativeModule('setCustomThemeZip')
      .setCustomThemeZip(id, bytes);
    return KernelNativeBridge.packThemeValidationResult(res);
  }

  public static setCustomThemeShareCode(id: number, code: string): Array<string> {
    const res: RawNapiThemeValidationResult = KernelNativeBridge
      .requireNativeModule('setCustomThemeShareCode')
      .setCustomThemeShareCode(id, code);
    return KernelNativeBridge.packThemeValidationResult(res);
  }

  public static clearCustomTheme(id: number): void {
    KernelNativeBridge.requireNativeModule('clearCustomTheme').clearCustomTheme(id);
  }

  public static setVisualEffectIdlePowerSave(enabled: boolean): void {
    KernelNativeBridge
      .requireNativeModule('setVisualEffectIdlePowerSave')
      .setVisualEffectIdlePowerSave(enabled);
  }

  public static resolveEffectiveTone(
    userTone: number,
    tonePolicy: number,
    bgRgb: number,
    meanLuma: number = -1
  ): number {
    return KernelNativeBridge
      .requireNativeModule('resolveEffectiveTone')
      .resolveEffectiveTone(userTone, tonePolicy, bgRgb >>> 0, Number.isFinite(meanLuma) ? meanLuma : -1);
  }

  public static inflateZlibUtf8(data: Uint8Array): string {
    return KernelNativeBridge
      .requireNativeModule('inflateZlibUtf8')
      .inflateZlibUtf8(data);
  }

  public static attachXComponentSurface(componentId: string, surfaceId: string): boolean {
    return KernelNativeBridge
      .requireNativeModule('attachXComponentSurface')
      .attachXComponentSurface(componentId, surfaceId);
  }

  public static detachXComponentSurface(componentId: string): void {
    KernelNativeBridge
      .requireNativeModule('detachXComponentSurface')
      .detachXComponentSurface(componentId);
  }

  public static micCaptureCreate(
    config: NativeMicCaptureConfig,
    audioSourceHandle: number,
    onStateChanged: ((stateCode: number, detailCode: number) => void) | null = null
  ): number {
    const aExt: Object | null = audioSourceHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('micCaptureCreate.audioSource', audioSourceHandle)
      : null;
    const rawCfg: RawNapiMicCaptureConfig = {
      sampleRate: config.sampleRate,
      channels: config.channels,
      initialMuted: config.initialMuted,
      enableHardware3A: config.enableHardware3A
    };
    const micExt: Object | null = KernelNativeBridge
      .requireNativeModule('micCaptureCreate')
      .micCaptureCreate(rawCfg, aExt, onStateChanged);
    if (micExt === null) {
      return 0;
    }
    return KernelNativeBridge.registerExternalHandle(micExt);
  }

  public static micCaptureStart(micHandle: number): boolean {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return false;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureStart', micHandle);
    return KernelNativeBridge.requireNativeModule('micCaptureStart').micCaptureStart(micExt);
  }

  public static micCaptureStop(micHandle: number): void {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureStop', micHandle);
    KernelNativeBridge.requireNativeModule('micCaptureStop').micCaptureStop(micExt);
  }

  public static micCaptureDestroy(micHandle: number): void {
    if (micHandle <= 0) {
      return;
    }
    const micExt: Object | null = KernelNativeBridge.releaseExternalHandle(micHandle);
    if (micExt !== null) {
      KernelNativeBridge.requireNativeModule('micCaptureDestroy').micCaptureDestroy(micExt);
    }
  }

  public static micCaptureIsRunning(micHandle: number): boolean {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return false;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureIsRunning', micHandle);
    return KernelNativeBridge.requireNativeModule('micCaptureIsRunning').micCaptureIsRunning(micExt);
  }

  public static micCaptureSetMuted(micHandle: number, muted: boolean): void {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureSetMuted', micHandle);
    KernelNativeBridge.requireNativeModule('micCaptureSetMuted').micCaptureSetMuted(micExt, muted);
  }

  public static micCaptureSetHardware3A(micHandle: number, enabled: boolean): boolean {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return false;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureSetHardware3A', micHandle);
    return KernelNativeBridge
      .requireNativeModule('micCaptureSetHardware3A')
      .micCaptureSetHardware3A(micExt, enabled);
  }

  public static micCaptureGetAudioLevel(micHandle: number): number {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return 0;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureGetAudioLevel', micHandle);
    return KernelNativeBridge
      .requireNativeModule('micCaptureGetAudioLevel')
      .micCaptureGetAudioLevel(micExt);
  }

  public static micCaptureAttachRecorder(micHandle: number, recorderHandle: number): void {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureAttachRecorder', micHandle);
    const recExt: Object | null = recorderHandle > 0 && KernelNativeBridge.handleRegistry.has(recorderHandle)
      ? KernelNativeBridge.resolveExternalHandle('micCaptureAttachRecorder.recorder', recorderHandle)
      : null;
    KernelNativeBridge
      .requireNativeModule('micCaptureAttachRecorder')
      .micCaptureAttachRecorder(micExt, recExt);
  }

  public static micCaptureAttachOfflineAsr(
    micHandle: number,
    offlineAsrHandle: number,
    speakerIdentity: string,
    trackEpoch: string
  ): void {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureAttachOfflineAsr', micHandle);
    const asrExt: Object | null = offlineAsrHandle > 0 && KernelNativeBridge.handleRegistry.has(offlineAsrHandle)
      ? KernelNativeBridge.resolveExternalHandle('micCaptureAttachOfflineAsr.asr', offlineAsrHandle)
      : null;
    KernelNativeBridge
      .requireNativeModule('micCaptureAttachOfflineAsr')
      .micCaptureAttachOfflineAsr(micExt, asrExt, speakerIdentity, trackEpoch);
  }

  public static micCaptureSetPcm16kCallback(
    micHandle: number,
    onPcm16k: ((pcm16kMono: ArrayBuffer) => void) | null
  ): void {
    if (micHandle <= 0 || !KernelNativeBridge.handleRegistry.has(micHandle)) {
      return;
    }
    const micExt: Object = KernelNativeBridge.resolveExternalHandle('micCaptureSetPcm16kCallback', micHandle);
    KernelNativeBridge
      .requireNativeModule('micCaptureSetPcm16kCallback')
      .micCaptureSetPcm16kCallback(micExt, onPcm16k);
  }

  public static cameraCaptureCreate(
    config: RawNapiCameraCaptureConfig,
    videoSourceHandle: number,
    onState: ((stateCode: number, errorCode: number) => void) | null = null
  ): number {
    const vExt: Object | null = videoSourceHandle > 0
      ? KernelNativeBridge.resolveExternalHandle('cameraCaptureCreate.video', videoSourceHandle)
      : null;
    const capExt: Object | null = KernelNativeBridge
      .requireNativeModule('cameraCaptureCreate')
      .cameraCaptureCreate(config, vExt, onState);
    if (capExt === null) {
      return 0;
    }
    return KernelNativeBridge.registerExternalHandle(capExt);
  }

  public static cameraCaptureStart(captureHandle: number): boolean {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('cameraCaptureStart', captureHandle);
    return KernelNativeBridge.requireNativeModule('cameraCaptureStart').cameraCaptureStart(capExt);
  }

  public static cameraCaptureStop(captureHandle: number): void {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('cameraCaptureStop', captureHandle);
    KernelNativeBridge.requireNativeModule('cameraCaptureStop').cameraCaptureStop(capExt);
  }

  public static cameraCaptureIsRunning(captureHandle: number): boolean {
    if (captureHandle <= 0 || !KernelNativeBridge.handleRegistry.has(captureHandle)) {
      return false;
    }
    const capExt: Object = KernelNativeBridge.resolveExternalHandle('cameraCaptureIsRunning', captureHandle);
    return KernelNativeBridge.requireNativeModule('cameraCaptureIsRunning').cameraCaptureIsRunning(capExt);
  }

  public static cameraCaptureDestroy(captureHandle: number): void {
    if (captureHandle <= 0) {
      return;
    }
    const capExt: Object | null = KernelNativeBridge.releaseExternalHandle(captureHandle);
    if (capExt !== null) {
      KernelNativeBridge.requireNativeModule('cameraCaptureDestroy').cameraCaptureDestroy(capExt);
    }
  }

  private static sanitizeWbIdentifier(raw: string, fallback: string): string {
    const trimmed: string = raw.trim().replace(/[^a-zA-Z0-9\-_:]/g, '_').slice(0, 128);
    return trimmed.length > 0 ? trimmed : fallback;
  }

  private static mapStrokeToolToObjectKind(tool: number): number {
    switch (tool) {
      case 0:
        return C_WB_OBJ_PEN;
      case 1:
        return C_WB_OBJ_HIGHLIGHTER;
      case 3:
        return C_WB_OBJ_LINE;
      case 4:
        return C_WB_OBJ_RECTANGLE;
      case 5:
        return C_WB_OBJ_ELLIPSE;
      case 7:
        return C_WB_OBJ_ARROW;
      case 8:
        return C_WB_OBJ_TEXT;
      default:
        return -1;
    }
  }

  private static updateWhiteboardPageDimensions(
    wbRec: WhiteboardBindingRecord,
    snapshotJson: string
  ): void {
    if (snapshotJson.length === 0) {
      return;
    }
    try {
      const parsedObj: Object | null = JSON.parse(snapshotJson);
      if (parsedObj === null || typeof parsedObj !== 'object' || Array.isArray(parsedObj)) {
        return;
      }
      const root: Record<string, Object> = parsedObj as Record<string, Object>;
      const rawPages: Object | undefined = root['pages'];
      if (!Array.isArray(rawPages)) {
        return;
      }
      wbRec.pageDimensions.clear();
      const pagesArr: Array<Object> = rawPages as Array<Object>;
      for (let i: number = 0; i < pagesArr.length; i++) {
        const entry: Object = pagesArr[i];
        if (entry === null || typeof entry !== 'object' || Array.isArray(entry)) {
          continue;
        }
        const pageRec: Record<string, Object> = entry as Record<string, Object>;
        const rawId: Object | undefined = pageRec['id'];
        const pid: string = typeof rawId === 'string' && rawId.length > 0 ? rawId : `page-${i + 1}`;
        const rawW: number = Number(pageRec['width']);
        const rawH: number = Number(pageRec['height']);
        const w: number = Number.isFinite(rawW) && rawW >= 320 ? rawW : WB_DEFAULT_PAGE_WIDTH;
        const h: number = Number.isFinite(rawH) && rawH >= 180 ? rawH : WB_DEFAULT_PAGE_HEIGHT;
        wbRec.pageDimensions.set(pid, [w, h]);
      }
    } catch (err) {
      CohavoraLogger.warn('CohavoraWB', 'updateWhiteboardPageDimensions', err as Object);
    }
  }

  private static configureWhiteboardRecord(
    roomExt: Object,
    mod: CohavoraOhosNapiModule,
    wbRec: WhiteboardBindingRecord,
    docId: string,
    cleanLocal: string,
    cleanAuthority: string
  ): number {
    wbRec.localIdentity = cleanLocal;
    wbRec.authorityIdentity = cleanAuthority;
    const roomRec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(wbRec.roomHandle);
    const rc: number = mod.roomWhiteboardConfigure(
      roomExt,
      {
        documentId: docId,
        localIdentity: cleanLocal,
        authorityIdentity: cleanAuthority,
        tickIntervalMs: 200
      },
      {
        onProjection: (proj: RawNapiWhiteboardProjection): void => {
          wbRec.activePageId = proj.activePageId.length > 0 ? proj.activePageId : 'page-1';
          wbRec.pageEpoch = proj.activePageEpoch > 0 ? proj.activePageEpoch : 1;
          wbRec.interactionEpoch = proj.interactionEpoch > 0 ? proj.interactionEpoch : 1;
          const locked: boolean = proj.locked === true;
          const writersOpen: boolean = proj.writersOpen !== false;
          const snapshotChanged: boolean =
            proj.snapshotJson.length > 0 && proj.snapshotJson !== wbRec.latestSnapshotJson;
          const metaChanged: boolean =
            proj.sequence !== wbRec.lastSequence ||
            proj.state !== wbRec.lastState ||
            proj.canEdit !== wbRec.lastCanEdit ||
            proj.canAdmin !== wbRec.lastCanAdmin ||
            locked !== wbRec.lastLocked ||
            writersOpen !== wbRec.lastWritersOpen ||
            proj.authorityIdentity !== wbRec.lastAuthorityIdentity;
          if (!snapshotChanged && !metaChanged) {
            return;
          }
          wbRec.lastSequence = proj.sequence;
          wbRec.lastState = proj.state;
          wbRec.lastCanEdit = proj.canEdit;
          wbRec.lastCanAdmin = proj.canAdmin;
          wbRec.lastLocked = locked;
          wbRec.lastWritersOpen = writersOpen;
          wbRec.lastAuthorityIdentity = proj.authorityIdentity;
          if (proj.snapshotJson.length > 0) {
            wbRec.latestSnapshotJson = proj.snapshotJson;
            KernelNativeBridge.updateWhiteboardPageDimensions(wbRec, proj.snapshotJson);
          }
          CohavoraLogger.info(
            'CohavoraWB',
            'projection',
            `seq=${proj.sequence} state=${proj.state} doc=${proj.documentId} authRef=${CohavoraLogger.ref(proj.authorityIdentity)} canEdit=${proj.canEdit} canAdmin=${proj.canAdmin} locked=${locked} page=${wbRec.activePageId}`
          );
          if (roomRec !== undefined) {
            const projection: NativeWhiteboardProjection = {
              sequence: proj.sequence,
              state: proj.state,
              canEdit: proj.canEdit,
              canAdmin: proj.canAdmin,
              locked: locked,
              writersOpen: writersOpen,
              hasContent: proj.hasContent,
              documentId: proj.documentId.length > 0 ? proj.documentId : docId,
              localIdentity: proj.localIdentity,
              authorityIdentity: proj.authorityIdentity,
              activePageId: wbRec.activePageId,
              activePageEpoch: wbRec.pageEpoch,
              interactionEpoch: wbRec.interactionEpoch,
              snapshotJson: wbRec.latestSnapshotJson
            };
            roomRec.callbacks.onWhiteboardProjection?.(projection);
            if (proj.snapshotJson.length > 0) {
              roomRec.callbacks.onWhiteboardSnapshot?.(proj.snapshotJson);
            }
          }
        },
        onCommandRejected: (commandId: string): void => {
          CohavoraLogger.warn('CohavoraWB', 'commandRejected', `id=${commandId}`);
        }
      }
    );
    CohavoraLogger.info(
      'CohavoraWB',
      'configure',
      `rc=${rc} doc=${docId} localRef=${CohavoraLogger.ref(cleanLocal)} authRef=${CohavoraLogger.ref(cleanAuthority)}`
    );
    return rc;
  }

  public static whiteboardCreate(
    roomHandle: number,
    boardId: string,
    localIdentity: string = 'local',
    authorityIdentity: string = '',
    roomSid: string = ''
  ): number {
    const cleanAuthRaw: string = authorityIdentity.trim();
    const cleanSid: string = roomSid.trim();
    if (cleanAuthRaw.length === 0 || cleanSid.length === 0) {
      return 0;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('whiteboardCreate', roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomWhiteboardConfigure');
    const docRes = mod.whiteboardDeriveDocumentId(boardId, cleanSid);
    if (docRes.status !== 0 || docRes.documentId.length === 0) {
      return 0;
    }
    const docId: string = docRes.documentId;
    const cleanLocal: string = KernelNativeBridge.sanitizeWbIdentifier(localIdentity, 'local');
    const cleanAuthority: string = KernelNativeBridge.sanitizeWbIdentifier(cleanAuthRaw, '');
    if (cleanAuthority.length === 0) {
      return 0;
    }

    KernelNativeBridge.nextWbHandleId += 1;
    const wbHandle: number = KernelNativeBridge.nextWbHandleId;
    const wbRec: WhiteboardBindingRecord = new WhiteboardBindingRecord(wbHandle, roomHandle, docId);
    KernelNativeBridge.whiteboardRecords.set(wbHandle, wbRec);

    const rc: number = KernelNativeBridge.configureWhiteboardRecord(
      roomExt,
      mod,
      wbRec,
      docId,
      cleanLocal,
      cleanAuthority
    );
    if (rc !== 0) {
      KernelNativeBridge.whiteboardRecords.delete(wbHandle);
      return 0;
    }
    return wbHandle;
  }

  public static whiteboardUpdateAuthority(wbHandle: number, authorityIdentity: string): boolean {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    const cleanAuthRaw: string = authorityIdentity.trim();
    if (wbRec === undefined || cleanAuthRaw.length === 0 || !KernelNativeBridge.handleRegistry.has(wbRec.roomHandle)) {
      return false;
    }
    const cleanAuthority: string = KernelNativeBridge.sanitizeWbIdentifier(cleanAuthRaw, '');
    if (cleanAuthority.length === 0) {
      return false;
    }
    if (wbRec.authorityIdentity === cleanAuthority) {
      return true;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('whiteboardUpdateAuthority', wbRec.roomHandle);
    const mod: CohavoraOhosNapiModule = KernelNativeBridge.requireNativeModule('roomWhiteboardConfigure');
    const rc: number = KernelNativeBridge.configureWhiteboardRecord(
      roomExt,
      mod,
      wbRec,
      wbRec.documentId,
      wbRec.localIdentity,
      cleanAuthority
    );
    return rc === 0;
  }

  public static whiteboardDestroy(wbHandle: number): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    KernelNativeBridge.whiteboardRecords.delete(wbHandle);
    if (wbRec !== undefined && KernelNativeBridge.handleRegistry.has(wbRec.roomHandle)) {
      const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardRetire', wbRec.roomHandle);
      KernelNativeBridge.requireNativeModule('roomWhiteboardRetire').roomWhiteboardRetire(roomExt);
    }
  }

  public static whiteboardAddStroke(wbHandle: number, stroke: NativeWhiteboardStrokeInput): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    if (wbRec === undefined) {
      throw new CohavoraNativeAbiError('whiteboardAddStroke', `Invalid whiteboard handle: ${wbHandle}`, wbHandle);
    }
    const objKind: number = KernelNativeBridge.mapStrokeToolToObjectKind(stroke.tool);
    if (objKind < 0 || stroke.points.length === 0) {
      return;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    const dims: [number, number] | undefined = wbRec.pageDimensions.get(wbRec.activePageId);
    const pageW: number = dims !== undefined ? dims[0] : WB_DEFAULT_PAGE_WIDTH;
    const pageH: number = dims !== undefined ? dims[1] : WB_DEFAULT_PAGE_HEIGHT;
    const pts: Array<RawNapiWbPoint> = [];
    if (objKind === C_WB_OBJ_TEXT) {
      const textVal: string = (stroke.text ?? '').trim();
      if (textVal.length === 0) {
        return;
      }
      const rawX: number = Math.min(1.0, Math.max(0.0, stroke.points[0].x)) * pageW;
      const rawY: number = Math.min(1.0, Math.max(0.0, stroke.points[0].y)) * pageH;
      const boxW: number = Math.min(pageW * 0.45, Math.max(140.0, textVal.length * 20.0));
      const boxH: number = Math.min(pageH * 0.25, 48.0);
      const x0: number = Math.min(Math.max(0.0, pageW - boxW), Math.max(0.0, rawX));
      const y0: number = Math.min(Math.max(0.0, pageH - boxH), Math.max(0.0, rawY));
      const x1: number = Math.min(pageW, x0 + boxW);
      const y1: number = Math.min(pageH, y0 + boxH);
      pts.push({ x: x0, y: y0 });
      pts.push({ x: x1, y: y1 });
      wbRec.cmdSeq += 1;
      const objId: string = KernelNativeBridge.sanitizeWbIdentifier(stroke.id, `obj_${wbRec.cmdSeq}`);
      const rcText: number = KernelNativeBridge
        .requireNativeModule('roomWhiteboardSubmitCommand')
        .roomWhiteboardSubmitCommand(roomExt, {
          commandKind: C_WB_CMD_ADD,
          commandId: `cmd_${wbRec.cmdSeq}`,
          pageId: wbRec.activePageId,
          pageEpoch: wbRec.pageEpoch,
          interactionEpoch: wbRec.interactionEpoch,
          objectId: objId,
          objectKind: C_WB_OBJ_TEXT,
          colorArgb: (stroke.colorArgb & 0x00FFFFFF) >>> 0,
          width: Math.min(64.0, Math.max(1.0, stroke.widthNormalized * 400.0)),
          fontSize: 28.0,
          text: textVal,
          points: pts
        });
      CohavoraLogger.info('CohavoraWB', 'submitText', `rc=${rcText} page=${wbRec.activePageId} obj=${objId}`);
      return;
    }

    if (objKind >= C_WB_OBJ_LINE && objKind <= C_WB_OBJ_ARROW) {
      const p0: NativeWhiteboardPoint = stroke.points[0];
      const p1: NativeWhiteboardPoint = stroke.points[stroke.points.length - 1];
      pts.push({
        x: Math.min(1.0, Math.max(0.0, p0.x)) * pageW,
        y: Math.min(1.0, Math.max(0.0, p0.y)) * pageH
      });
      pts.push({
        x: Math.min(1.0, Math.max(0.0, p1.x)) * pageW,
        y: Math.min(1.0, Math.max(0.0, p1.y)) * pageH
      });
    } else {
      for (let i: number = 0; i < stroke.points.length; i++) {
        pts.push({
          x: Math.min(1.0, Math.max(0.0, stroke.points[i].x)) * pageW,
          y: Math.min(1.0, Math.max(0.0, stroke.points[i].y)) * pageH
        });
      }
    }

    wbRec.cmdSeq += 1;
    const objId: string = KernelNativeBridge.sanitizeWbIdentifier(stroke.id, `obj_${wbRec.cmdSeq}`);
    const rcStroke: number = KernelNativeBridge
      .requireNativeModule('roomWhiteboardSubmitCommand')
      .roomWhiteboardSubmitCommand(roomExt, {
        commandKind: C_WB_CMD_ADD,
        commandId: `cmd_${wbRec.cmdSeq}`,
        pageId: wbRec.activePageId,
        pageEpoch: wbRec.pageEpoch,
        interactionEpoch: wbRec.interactionEpoch,
        objectId: objId,
        objectKind: objKind,
        colorArgb: (stroke.colorArgb & 0x00FFFFFF) >>> 0,
        width: Math.min(64.0, Math.max(1.0, stroke.widthNormalized * 400.0)),
        fontSize: 28.0,
        points: pts
      });
    CohavoraLogger.info('CohavoraWB', 'submitStroke', `rc=${rcStroke} kind=${objKind} page=${wbRec.activePageId} obj=${objId}`);
  }

  public static whiteboardEraseObject(wbHandle: number, objectId: string): number {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    const cleanTarget: string = objectId.trim();
    if (wbRec === undefined || cleanTarget.length === 0) {
      return -1;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    return KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_ERASE,
      commandId: `cmd_${wbRec.cmdSeq}`,
      targetId: cleanTarget,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardAddPage(wbHandle: number, newPageId: string): number {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    const cleanTarget: string = KernelNativeBridge.sanitizeWbIdentifier(newPageId, '');
    if (wbRec === undefined || cleanTarget.length === 0) {
      return -1;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    return KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_ADD_PAGE,
      commandId: `cmd_${wbRec.cmdSeq}`,
      targetId: cleanTarget,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardSelectPage(wbHandle: number, targetPageId: string): number {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    const cleanTarget: string = targetPageId.trim();
    if (wbRec === undefined || cleanTarget.length === 0) {
      return -1;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    return KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_SELECT_PAGE,
      commandId: `cmd_${wbRec.cmdSeq}`,
      targetId: cleanTarget,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardUndo(wbHandle: number): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    if (wbRec === undefined) {
      return;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_UNDO,
      commandId: `cmd_${wbRec.cmdSeq}`,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardRedo(wbHandle: number): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    if (wbRec === undefined) {
      return;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_REDO,
      commandId: `cmd_${wbRec.cmdSeq}`,
      targetId: `redo_${wbRec.cmdSeq}`,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardClear(wbHandle: number): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    if (wbRec === undefined) {
      return;
    }
    wbRec.cmdSeq += 1;
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomWhiteboardSubmitCommand', wbRec.roomHandle);
    KernelNativeBridge.requireNativeModule('roomWhiteboardSubmitCommand').roomWhiteboardSubmitCommand(roomExt, {
      commandKind: C_WB_CMD_CLEAR,
      commandId: `cmd_${wbRec.cmdSeq}`,
      pageId: wbRec.activePageId,
      pageEpoch: wbRec.pageEpoch,
      interactionEpoch: wbRec.interactionEpoch
    });
  }

  public static whiteboardApplyRemoteJson(wbHandle: number, snapshotJson: string): void {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    if (wbRec === undefined || snapshotJson.trim().length === 0) {
      return;
    }
    if (snapshotJson === wbRec.latestSnapshotJson) {
      return;
    }
    wbRec.latestSnapshotJson = snapshotJson;
    const roomRec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(wbRec.roomHandle);
    if (roomRec !== undefined) {
      roomRec.callbacks.onWhiteboardSnapshot?.(snapshotJson);
    }
  }

  public static whiteboardExportSnapshotJson(wbHandle: number): string {
    const wbRec: WhiteboardBindingRecord | undefined = KernelNativeBridge.whiteboardRecords.get(wbHandle);
    return wbRec !== undefined && wbRec.latestSnapshotJson.length > 0
      ? wbRec.latestSnapshotJson
      : '{"pages":[]}';
  }

  public static assertHandle(op: string, handle: number): void {
    if (handle <= 0 || Number.isNaN(handle)) {
      throw new CohavoraNativeAbiError(op, `Invalid native handle: ${handle}`, handle);
    }
  }

  public static assertStatus(op: string, code: number): void {
    if (code !== 0) {
      throw new CohavoraNativeAbiError(op, 'Native kernel returned non-zero status', code);
    }
  }

  private static markSourceDestroyedInRooms(sourceHandle: number): void {
    if (sourceHandle <= 0) {
      return;
    }
    KernelNativeBridge.roomRecords.forEach((rec: RoomStateRecord) => {
      KernelNativeBridge.cancelPublication(rec, sourceHandle);
      rec.pendingVideoStops.get(sourceHandle)?.(false);
      const existingSid: string | undefined = rec.publishedSidsBySource.get(sourceHandle);
      if (existingSid !== undefined) {
        rec.publishedSidsBySource.delete(sourceHandle);
        if (rec.sourceBySid.get(existingSid) === sourceHandle) rec.sourceBySid.delete(existingSid);
      }
    });
  }

  private static normalizeParticipantKind(rawKind: number): KernelParticipantKind {
    switch (rawKind) {
      case KernelParticipantKind.STANDARD:
        return KernelParticipantKind.STANDARD;
      case KernelParticipantKind.INGRESS:
        return KernelParticipantKind.INGRESS;
      case KernelParticipantKind.EGRESS:
        return KernelParticipantKind.EGRESS;
      case KernelParticipantKind.SIP:
        return KernelParticipantKind.SIP;
      case KernelParticipantKind.AGENT:
        return KernelParticipantKind.AGENT;
      case KernelParticipantKind.CONNECTOR:
        return KernelParticipantKind.CONNECTOR;
      case KernelParticipantKind.BRIDGE:
        return KernelParticipantKind.BRIDGE;
      default:
        return KernelParticipantKind.UNKNOWN;
    }
  }

  private static readParticipantKind(item: RawNapiParticipantInfo): number {
    const rec: Record<string, Object> = (item as Object) as Record<string, Object>;
    const rawKind: Object | undefined = rec['kind'];
    if (rawKind !== undefined) {
      if (typeof rawKind === 'number' && Number.isInteger(rawKind)) {
        return KernelNativeBridge.normalizeParticipantKind(rawKind);
      }
      return KernelParticipantKind.UNKNOWN;
    }
    const rawIsSip: Object | undefined = rec['isSip'];
    if (typeof rawIsSip === 'boolean' && rawIsSip) {
      return KernelParticipantKind.SIP;
    }
    return KernelParticipantKind.UNKNOWN;
  }

  public static roomRefreshParticipant(roomHandle: number, identity: string): boolean {
    const rec = KernelNativeBridge.roomRecords.get(roomHandle);
    if (rec === undefined || !identity || !KernelNativeBridge.handleRegistry.has(roomHandle)) return false;
    KernelNativeBridge.syncRoomParticipants(rec, identity);
    return KernelNativeBridge.roomRecords.get(roomHandle) === rec && rec.knownParticipants.has(identity);
  }

  public static roomHasRemoteParticipant(roomHandle: number, identity: string, sid: string): boolean {
    if (!identity || !sid || !KernelNativeBridge.roomRecords.has(roomHandle) ||
      !KernelNativeBridge.handleRegistry.has(roomHandle)) return false;
    const room = KernelNativeBridge.resolveExternalHandle('roomHasRemoteParticipant', roomHandle);
    return KernelNativeBridge.requireNativeModule('roomHasRemoteParticipant')
      .roomHasRemoteParticipant(room, identity, sid);
  }

  private static acceptRemoteEvent(rec: RoomStateRecord, identity: string, sid: string): boolean {
    if (!sid || !identity || KernelNativeBridge.roomRecords.get(rec.roomHandle) !== rec) return false;
    // A listen-only sender may beat its first roster event. A snapshot can
    // establish membership, but cannot supply the sender SID of a queued event.
    if (rec.knownParticipantSids.get(identity) === sid &&
      KernelNativeBridge.roomHasRemoteParticipant(rec.roomHandle, identity, sid)) return true;
    KernelNativeBridge.syncRoomParticipants(rec, identity);
    return KernelNativeBridge.roomRecords.get(rec.roomHandle) === rec &&
      rec.knownParticipantSids.get(identity) === sid &&
      KernelNativeBridge.roomHasRemoteParticipant(rec.roomHandle, identity, sid);
  }

  private static acceptSpeaker(rec: RoomStateRecord, identity: string, sid: string): boolean {
    if (!identity || !KernelNativeBridge.handleRegistry.has(rec.roomHandle)) return false;
    // Captions published by an agent can describe a different participant, including ourselves.
    if (KernelNativeBridge.roomHasRemoteParticipant(rec.roomHandle, identity, sid)) {
      return rec.knownParticipantSids.get(identity) === sid ||
        KernelNativeBridge.acceptRemoteEvent(rec, identity, sid);
    }
    const room = KernelNativeBridge.resolveExternalHandle('roomGetParticipants', rec.roomHandle);
    return KernelNativeBridge.requireNativeModule('roomGetParticipants').roomGetParticipants(room)
      .some((item: RawNapiParticipantInfo): boolean => item.isLocal && item.identity === identity && item.sid === sid);
  }

  private static acceptAudioEvent(rec: RoomStateRecord, identity: string, trackSid: string, sid: string): boolean {
    const track = rec.remoteTracks.get(trackSid);
    return track !== undefined && !track.muted && track.kind === KernelTrackKind.AUDIO &&
      track.identity === identity && track.participantSid === sid &&
      KernelNativeBridge.roomRecords.get(rec.roomHandle) === rec &&
      KernelNativeBridge.roomHasRemoteParticipant(rec.roomHandle, identity, sid);
  }

  private static syncRemoteCatalog(rec: RoomStateRecord, generation: number, revision: number,
    publications: Array<RawNapiRemoteMediaCatalogPublication>): void {
    if (KernelNativeBridge.roomRecords.get(rec.roomHandle) !== rec ||
      (generation === rec.catalogGeneration && revision <= rec.catalogRevision) ||
      generation !== KernelNativeBridge.roomGetSessionGeneration(rec.roomHandle)) return;
    KernelNativeBridge.syncRoomParticipants(rec);
    if (KernelNativeBridge.roomRecords.get(rec.roomHandle) !== rec) return;
    rec.catalogGeneration = generation;
    rec.catalogRevision = revision;
    rec.mutedPublications.clear();
    for (const item of publications) {
      if (!item.participantSid || rec.knownParticipantSids.get(item.participantIdentity) !== item.participantSid) continue;
      if (item.muted) rec.mutedPublications.set(item.publicationSid, item.participantSid);
      const track = rec.remoteTracks.get(item.publicationSid);
      if (!track || track.identity !== item.participantIdentity || track.participantSid !== item.participantSid ||
        track.kind !== item.kind || track.source !== item.source || track.muted === item.muted) continue;
      track.muted = item.muted;
      // A catalog update must never re-subscribe a superseded track.
      rec.callbacks.onTrackEvent?.(2, track.identity, item.publicationSid, track.source, track.kind,
        track.muted, item.publicationSid, track.participantSid);
    }
  }

  private static retireRemoteTracks(rec: RoomStateRecord, sid: string): void {
    if (!sid) return;
    rec.remoteTracks.forEach((track: RemoteTrackBinding, trackSid: string): void => {
      if (track.participantSid === sid) rec.remoteTracks.delete(trackSid);
    });
    rec.mutedPublications.forEach((owner: string, trackSid: string): void => {
      if (owner === sid) rec.mutedPublications.delete(trackSid);
    });
  }

  private static syncRoomParticipants(rec: RoomStateRecord, sender: string = ''): void {
    if (!KernelNativeBridge.handleRegistry.has(rec.roomHandle)) {
      return;
    }
    const roomExt: Object = KernelNativeBridge.resolveExternalHandle('roomGetParticipants', rec.roomHandle);
    const list: Array<RawNapiParticipantInfo> = KernelNativeBridge
      .requireNativeModule('roomGetParticipants')
      .roomGetParticipants(roomExt);
    // Only project the sender when resolving an event that overtook the roster.
    const currentSet: Set<string> | null = sender ? null : new Set<string>();
    for (let i: number = 0; i < list.length; i++) {
      const item: RawNapiParticipantInfo = list[i];
      if (item.isLocal || item.identity.length === 0 || (sender.length > 0 && item.identity !== sender)) {
        continue;
      }
      currentSet?.add(item.identity);
      const itemKind: number = KernelNativeBridge.readParticipantKind(item);
      const prevName: string | undefined = rec.knownParticipants.get(item.identity);
      const prevKind: number | undefined = rec.knownParticipantKinds.get(item.identity);
      const sid: string = item.sid ?? '';
      if (prevName === undefined || prevName !== item.name || prevKind !== itemKind ||
        rec.knownParticipantSids.get(item.identity) !== sid) {
        const previous = rec.knownParticipantSids.get(item.identity);
        if (previous && previous !== sid) KernelNativeBridge.retireRemoteTracks(rec, previous);
        rec.knownParticipantSids.set(item.identity, sid);
        rec.knownParticipants.set(item.identity, item.name);
        rec.knownParticipantKinds.set(item.identity, itemKind);
        rec.callbacks.onParticipantEvent?.(
          0,
          item.identity,
          item.name,
          '',
          itemKind,
          itemKind === KernelParticipantKind.SIP,
          sid
        );
      }
      if (sender.length > 0) return;
    }
    const departed: Array<string> = [];
    if (currentSet === null) {
      if (rec.knownParticipants.has(sender)) departed.push(sender);
    } else {
      rec.knownParticipants.forEach((_name: string, identity: string) => {
        if (!currentSet.has(identity)) departed.push(identity);
      });
    }
    for (let i: number = 0; i < departed.length; i++) {
      const id: string = departed[i];
      const oldName: string = rec.knownParticipants.get(id) ?? id;
      const oldKind: number = rec.knownParticipantKinds.get(id) ?? KernelParticipantKind.UNKNOWN;
      const oldSid: string = rec.knownParticipantSids.get(id) ?? '';
      KernelNativeBridge.retireRemoteTracks(rec, oldSid);
      rec.knownParticipants.delete(id);
      rec.knownParticipantKinds.delete(id);
      rec.knownParticipantSids.delete(id);
      rec.callbacks.onParticipantEvent?.(
        1,
        id,
        oldName,
        '',
        oldKind,
        oldKind === KernelParticipantKind.SIP,
        oldSid
      );
    }
  }

  private static resolveSidToken(roomHandle: number, roomExt: Object, trackSid: string): string {
    const rec: RoomStateRecord | undefined = KernelNativeBridge.roomRecords.get(roomHandle);
    const pending = KernelNativeBridge.pendingSource(trackSid);
    const candidate = pending > 0 ? rec?.publishedSidsBySource.get(pending) ?? '' : trackSid;
    if (candidate.length === 0) return '';
    const resolved = KernelNativeBridge
      .requireNativeModule('roomResolveLocalTrackSid')
      .roomResolveLocalTrackSid(roomExt, candidate);
    if (resolved.status === 0 && resolved.trackSid.length > 0) {
      const previous = pending > 0 ? pending : rec?.sourceBySid.get(candidate);
      const live = rec?.sourceBySid.get(resolved.trackSid);
      if (previous !== undefined && live !== undefined && previous !== live) return '';
      return resolved.trackSid;
    }
    return candidate;
  }

  private static copyUint8ToArrayBuffer(src: Uint8Array): ArrayBuffer {
    const copy: Uint8Array = new Uint8Array(src.byteLength);
    copy.set(src);
    return copy.buffer;
  }
}
