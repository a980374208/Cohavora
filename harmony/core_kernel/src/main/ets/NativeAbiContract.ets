// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

/**
 * Canonical OHOS NAPI <-> C11 ABI contract for Cohavora.
 * Single Source of Truth:
 *   - C11 Kernel ABI: src/kernel_c/cohavora_kernel_c.h (ABI version 4, tag "v4")
 *   - C11 Business ABI: src/business_c/cohavora_business_c.h (ABI version 1, tag "v1")
 *   - Native NAPI shared library: libcohavora_ohos_napi.so
 */

export const EXPECTED_KERNEL_ABI_VERSION: number = 4;
export const EXPECTED_KERNEL_ABI_TAG: string = 'v4';
export const EXPECTED_BUSINESS_ABI_VERSION: number = 1;
export const EXPECTED_BUSINESS_ABI_TAG: string = 'v1';
export const NATIVE_NAPI_LIBRARY_NAME: string = 'cohavora_ohos_napi';
export const KERNEL_FRAME_META_FRAME_ID: number = 2;

export enum KernelVideoEncoderPreference {
  AUTO = 0,
  HARDWARE_FIRST = 1,
  SOFTWARE_ONLY = 2
}

export enum KernelTrackKind {
  UNKNOWN = 0,
  AUDIO = 1,
  VIDEO = 2
}

export enum KernelTrackSource {
  UNKNOWN = 0,
  CAMERA = 1,
  MICROPHONE = 2,
  SCREEN_SHARE = 3,
  SCREEN_SHARE_AUDIO = 4
}

export enum KernelVideoLayoutMode {
  AUTO = 0,
  GRID = 1,
  SPEAKER = 2,
  PIP = 3
}

export enum KernelLocalVideoTarget {
  NONE = 0,
  CAMERA = 1,
  SCREEN_SHARE = 2
}

// Stable C ABI values. Missing or unknown origins confer no control authority.
export enum KernelSenderOrigin {
  UNKNOWN = 0,
  SERVER = 1,
  REMOTE = 2,
  LOCAL = 3,
  UNRESOLVED = 4
}

export enum KernelParticipantKind {
  UNKNOWN = -1,
  STANDARD = 0,
  INGRESS = 1,
  EGRESS = 2,
  SIP = 3,
  AGENT = 4,
  CONNECTOR = 7,
  BRIDGE = 8
}

export enum KernelConnectionState {
  DISCONNECTED = 0,
  CONNECTING = 1,
  CONNECTED = 2,
  RECONNECTING = 3,
  FAILED = 4
}

export enum KernelVideoFormat {
  RGBA8888 = 0,
  RGBA = 0,
  BGRA8888 = 1,
  NV21 = 2,
  I420 = 3,
  OHOS_NATIVE_BUFFER = 4
}

export enum KernelNetworkPathKind {
  NONE = 0,
  WIFI = 1,
  CELLULAR = 2,
  ETHERNET = 3,
  VPN = 4,
  OTHER = 5
}

export class CohavoraNativeAbiError extends Error {
  public readonly operation: string;
  public readonly code: number;

  constructor(operation: string, message: string, code: number = -1) {
    super(`[${operation}] ${message} (code=${code})`);
    this.name = 'CohavoraNativeAbiError';
    this.operation = operation;
    this.code = code;
  }
}

export interface KernelCapabilitySummary {
  abiVersion: number;
  abiTag: string;
  businessAbiVersion: number;
  businessAbiTag: string;
  supportsAudio: boolean;
  supportsVideo: boolean;
  supportsScreenShare: boolean;
  supportsDataChannel: boolean;
  supportsE2ee: boolean;
  supportsWhiteboard: boolean;
  supportsVirtualBackground: boolean;
  e2eeBackendAvailable: boolean;
  avcodecOhosAvailable: boolean;
  activeVideoCodec: string;
  videoEncoderSummary: string;
  videoDecoderSummary: string;
  hwAvcName: string;
  hwHevcName: string;
}

export interface NativeKernelInitConfig {
  logLevel: number;
  appName: string;
  enableMetrics: boolean;
}

export interface NativeCapabilities {
  supportsAudio: boolean;
  supportsVideo: boolean;
  supportsScreenShare: boolean;
  supportsDataChannel: boolean;
  supportsE2ee: boolean;
  supportsWhiteboard: boolean;
  supportsVirtualBackground: boolean;
}

export interface NativeVideoEncoderCapabilities {
  preferredCodec: string;
  softwareAvailable: boolean;
  hardwareAvailable: boolean;
  avcodecOhosAvailable: boolean;
  activeCodec: string;
  hwH264: boolean;
  hwH265: boolean;
  swH264: boolean;
  swH265: boolean;
  swVp8: boolean;
  swVp9: boolean;
  swAv1: boolean;
  openH264Available: boolean;
  hwH264Name: string;
  hwH265Name: string;
  swH264Name: string;
  swH265Name: string;
  decHwH264: boolean;
  decSwH264: boolean;
  decHwH265: boolean;
  decSwH265: boolean;
  decHwVp8: boolean;
  decHwVp9: boolean;
  decHwAv1: boolean;
  decHwH264Name: string;
  decHwH265Name: string;
  encoderSummary: string;
  decoderSummary: string;
}

export interface NativeRoomCallbacks {
  onConnectionState?: (state: number, reason: number, message: string) => void;
  onParticipantEvent?: (
    eventType: number,
    participantIdentity: string,
    participantName: string,
    metadata: string,
    participantKind?: number,
    isSip?: boolean,
    participantSid?: string
  ) => void;
  onTrackEvent?: (
    eventType: number,
    participantIdentity: string,
    trackSid: string,
    source: number,
    kind: number,
    muted: boolean,
    streamId: string,
    participantSid: string
  ) => void;
  onActiveSpeakers?: (identities: Array<string>) => void;
  onDataPacket?: (
    senderIdentity: string,
    topic: string,
    payload: ArrayBuffer,
    reliable: boolean,
    origin: KernelSenderOrigin,
    participantSid: string
  ) => void;
  onTextStream?: (
    senderIdentity: string,
    topic: string,
    streamId: string,
    text: string,
    participantSid: string
  ) => void;
  onRemoteAudioFrame?: (
    participantIdentity: string,
    trackSid: string,
    pcm: Int16Array,
    sampleRate: number,
    channels: number,
    participantSid: string
  ) => void;
  onRemoteVoiceActivity?: (
    participantIdentity: string,
    trackSid: string,
    speaking: boolean,
    participantSid: string
  ) => void;
  onRemoteDataTrackPublished?: (
    participantIdentity: string,
    trackSid: string,
    trackName: string,
    usesE2ee: boolean,
    participantSid?: string
  ) => void;
  onRemoteDataTrackUnpublished?: (
    participantIdentity: string,
    trackSid: string,
    participantSid?: string
  ) => void;
  onRemoteDataTrackFrame?: (
    participantIdentity: string,
    trackSid: string,
    payload: ArrayBuffer,
    hasTimestamp: boolean,
    timestampUs: number,
    participantSid: string,
    subscriptionId: bigint
  ) => void;
  onRemoteDataTrackClosed?: (
    trackSid: string,
    status: number,
    detail: string,
    participantIdentity: string,
    participantSid: string,
    subscriptionId: bigint
  ) => void;
  onTranscriptionSegment?: (
    speakerIdentity: string,
    segmentId: string,
    text: string,
    sourceText: string,
    language: string,
    startTimeMs: number,
    isFinal: boolean,
    isTranslated: boolean,
    speakerSid?: string
  ) => void;
  onBinaryStream?: (
    senderIdentity: string,
    topic: string,
    streamId: string,
    data: ArrayBuffer
  ) => void;
  onWhiteboardSnapshot?: (snapshotJson: string) => void;
  onWhiteboardProjection?: (projection: NativeWhiteboardProjection) => void;
  onRemoteParticipantStateChanged?: (
    participantIdentity: string,
    stateJson: string
  ) => void;
  onConnectionQualityChanged?: (
    participantIdentity: string,
    quality: number
  ) => void;
  onE2eeStateChanged?: (
    participantIdentity: string,
    trackSid: string,
    state: number
  ) => void;
  onAudioLevel?: (participantIdentity: string, level: number, active: boolean) => void;
  onSipDtmf?: (participantIdentity: string, code: number, digit: string) => void;
}

export interface NativeIceServer {
  urls: Array<string>;
  username?: string;
  credential?: string;
}

export interface NativeRtcConfig {
  iceServers: Array<NativeIceServer>;
  iceTransportType: number;
  continualGatheringPolicy: number;
  forceRelay: boolean;
}

export interface NativeDataTrackSubscribeOptions {
  bufferSize?: number;
  targetFps?: number;
  maxPartialFrames?: number;
}

export interface NativeConnectOptions {
  url: string;
  token: string;
  autoSubscribe: boolean;
  adaptiveStream: boolean;
  dynacast: boolean;
  connectTimeoutMs: number;
  allowInsecureTransport?: boolean;
  signalingOnly?: boolean;
  autoSubscribeDataTrack?: boolean;
  enablePacketTrailer?: boolean;
  rtcConfig?: NativeRtcConfig;
  videoBudget?: number;
  defaultGridPageSize?: number;
  sidebarLimit?: number;
}

export interface NativePublishAudioOptions {
  name: string;
  source: number;
  dtx: boolean;
  red: boolean;
}

export interface NativePublishVideoOptions {
  name: string;
  source: number;
  width: number;
  height: number;
  fps: number;
  maxBitrateBps: number;
  simulcast: boolean;
  videoCodec?: string;
  frameMetadataFlags?: number;
  encoderBackend?: number;
}

export interface NativeVideoFrameMetadata {
  hasUserTimestampUs: boolean;
  userTimestampUs: number;
  hasFrameId: boolean;
  frameId: number;
  userData: Uint8Array | null;
}

export interface NativeVideoFrameMetadataInput {
  hasUserTimestampUs?: boolean;
  userTimestampUs?: number;
  hasFrameId?: boolean;
  frameId?: number;
  userData?: ArrayBuffer | Uint8Array | null;
}

export interface NativeEncodedVideoPacket {
  data: ArrayBuffer | Uint8Array;
  timestampUs?: number;
  rtpTimestamp?: number;
  isKeyFrame?: boolean;
  encodedWidth?: number;
  encodedHeight?: number;
  rotationDegrees?: number;
  metadata?: NativeVideoFrameMetadataInput | null;
}

export interface NativeEncodedVideoFeedback {
  requestKeyFrame: boolean;
  hasTargetBitrateBps: boolean;
  targetBitrateBps: number;
  hasTargetFps: boolean;
  targetFps: number;
}

export interface NativeTokenEndpointOptions {
  url: string;
  method?: string;
  headersJson?: string;
  timeoutMs?: number;
  cacheRefreshMarginS?: number;
  allowInsecureTransport?: boolean;
}

export interface NativeTokenFetchResult {
  status: number;
  httpStatus: number;
  serverUrl: string;
  participantToken: string;
  participantName: string;
  roomName: string;
  detail: string;
}

export interface NativeVideoSourceConfig {
  width: number;
  height: number;
  fps: number;
  format: number;
}

export interface NativeAudioSourceConfig {
  sampleRate: number;
  channels: number;
  frameDurationMs: number;
}

export type NativeOfflineAsrCallback = (
  speaker: string,
  track: string,
  segmentId: string,
  text: string,
  language: string,
  isFinal: boolean
) => void;

export interface NativeCaptionPublishOptions {
  language: string;
  speakerIdentity: string;
  speakerName: string;
  text: string;
  isFinal: boolean;
  seq: number;
  startTimeMs: number;
  endTimeMs: number;
  trackSid?: string;
  segmentId?: string;
  isTranslated?: boolean;
  sourceText?: string;
  sourceLanguage?: string;
}

export interface NativeViewportMediaPlan {
  maxVisibleVideoTiles: number;
  preferredMaxWidth: number;
  preferredMaxHeight: number;
  preferredFps: number;
  pinnedIdentity: string;
  visibleIdentities: Array<string>;
  layoutMode?: number;
  page?: number;
  pageSize?: number;
  stageWidth?: number;
  stageHeight?: number;
  devicePixelRatio?: number;
  remoteVideoEnabled?: boolean;
  windowVisible?: boolean;
  localParticipantPresent?: boolean;
  localScreenSharePresent?: boolean;
  pinnedLocalTarget?: number;
  shareParticipantIdentity?: string;
  shareTrackSid?: string;
  detachedShareActive?: boolean;
  detachedShareWidth?: number;
  detachedShareHeight?: number;
  detachedShareParticipantIdentity?: string;
  detachedShareTrackSid?: string;
}

export interface NativeQosStats {
  pipelineLatencyV2Json?: string;
  timestampMs: number;
  nativeTimestampMs?: number;
  monotonicSampledMs?: number;
  statsCachedReport?: boolean;
  windowReady?: boolean;
  rttMs: number;
  jitterMs: number;
  packetLossPct: number;
  windowPacketLossPercent?: number;
  totalBytesSent: number;
  totalBytesReceived: number;
  uplinkKbps?: number;
  downlinkKbps?: number;
  availableSendBitrateKbps: number;
  encodeFps: number;
  decodeFps: number;
  frameWidth: number;
  frameHeight: number;
  qualityTier: number;
  inboundPacketsReceived?: number;
  inboundPacketsLost?: number;
  outboundPacketsSent?: number;
  retransmittedPacketsSent?: number;
  videoSendWidth?: number;
  videoSendHeight?: number;
  videoRecvWidth?: number;
  videoRecvHeight?: number;
  videoFreezeCount?: number;
  videoFramesDropped?: number;
  audioJitterBufferDelayMs?: number;
  windowAudioJitterBufferDelayMs?: number;
  windowAudioConcealmentPercent?: number;
  audioConcealedSamples?: number;
  audioTotalSamples?: number;
  powerEfficientEncoder?: boolean;
  powerEfficientDecoder?: boolean;
  videoEncoderImpl?: string;
  videoDecoderImpl?: string;
  videoSendCodec?: string;
  videoRecvCodec?: string;
  audioCodec?: string;
  qualityLimitationReason?: string;
  transportProtocol?: string;
  peerConnectionCount?: number;
  successfulPeerConnectionCount?: number;
}

export interface NativeE2eeStatus {
  enabled: boolean;
  backendAvailable: boolean;
  encryptionType: number;
  policyRevision: number;
  keyEpoch: number;
  keyFingerprint: string;
  protectedTrackCount: number;
  activeTrackCount: number;
}

export interface NativeFrameTraceConfig {
  mode: number;
  sampleIntervalMs?: number;
  diagnosticDurationMs?: number;
  maxBytesPerSec?: number;
  sfuTrailerStripVerified?: boolean;
  targetTrackSids?: Array<string>;
}

export interface NativeFrameTraceSnapshotResult {
  status: number;
  json: string;
}

export interface NativeFramePresentationReport {
  frameId: number;
  status: number;
  source: number;
  presentId?: number;
  presentRefreshCount?: number;
  syncRefreshCount?: number;
  presentedAtSteadyUs?: number;
  trackSid?: string;
}

export interface NativeXComponentMetrics {
  bound: boolean;
  activeSurfaces: number;
  renderedFrames: number;
  droppedFrames: number;
  hwFrames: number;
  cpuFrames: number;
  width: number;
  height: number;
  lastPtsUs: number;
}

export interface NativeWhiteboardPoint {
  x: number;
  y: number;
  pressure: number;
}

export interface NativeWhiteboardStrokeInput {
  id: string;
  authorId: string;
  tool: number;
  colorArgb: number;
  widthNormalized: number;
  points: Array<NativeWhiteboardPoint>;
  createdAtMs: number;
  text?: string;
}

export interface NativeWhiteboardProjection {
  sequence: number;
  state: number;
  canEdit: boolean;
  canAdmin: boolean;
  locked: boolean;
  writersOpen: boolean;
  hasContent: boolean;
  documentId: string;
  localIdentity: string;
  authorityIdentity: string;
  activePageId: string;
  activePageEpoch: number;
  interactionEpoch: number;
  snapshotJson: string;
}

export interface NativeRecorderConfig {
  outputDir: string;
  filePrefix: string;
  recordAudio: boolean;
  recordVideo: boolean;
  maxSegmentMinutes: number;
}

export interface NativeRecorderStats {
  active: boolean;
  durationMs: number;
  bytesWritten: number;
  segmentCount: number;
  lastSegmentPath: string;
  lastError: string;
}

export interface NativeRecorderStateSnapshot {
  state: number;
  durationMs: number;
  dataBytesWritten: number;
  totalBytesWritten: number;
  droppedSamples: number;
}

export interface NativeMicCaptureConfig {
  sampleRate?: number;
  channels?: number;
  initialMuted?: boolean;
  enableHardware3A?: boolean;
}

export interface NativeSessionPolicy {
  reconnectMaxAttempts: number;
  reconnectBaseDelayMs: number;
  reconnectMaxDelayMs: number;
  connectTimeoutMs: number;
}

export interface NativeSessionStateSnapshot {
  phase: number;
  attempt: number;
  lastErrorCode: number;
  lastErrorMessage: string;
  canPublishMedia: boolean;
  canReconnect: boolean;
  nextBackoffMs: number;
  generation: number;
  networkPathKind: number;
}

export interface NativeMediaIntentInput {
  action: number;
  requestedValue: boolean;
  permissionGranted: boolean;
  hasHardwareDevice: boolean;
  roomConnected: boolean;
  activeShareOwnerId: string;
  localIdentity: string;
}

export interface NativeMediaIntentResult {
  allowed: boolean;
  effectiveValue: boolean;
  reasonCode: number;
  reasonMessage: string;
  requiresPermissionPrompt: boolean;
}

export interface NativeRemoteControlGrant {
  granted: boolean;
  controllerIdentity: string;
  targetIdentity: string;
  expiresAtMs: number;
  allowAnnotation: boolean;
}

export interface NativeControlInputEvent {
  eventType: number;
  normalizedX: number;
  normalizedY: number;
  deltaX: number;
  deltaY: number;
  keyCode: number;
  text: string;
  timestampMs: number;
}

export interface NativeAnnotationPoint {
  x: number;
  y: number;
}

export interface NativeAnnotationDrawEvent {
  strokeId: string;
  authorId: string;
  action: number;
  colorArgb: number;
  widthNormalized: number;
  points: Array<NativeAnnotationPoint>;
  targetStreamId: string;
}

export interface NativeChatAttachmentValidation {
  valid: boolean;
  mimeType: string;
  sizeBytes: number;
  sha256Hex: string;
  base64Preview: string;
  errorMessage: string;
}

export interface NativeEndpointEvaluateResult {
  status: number;
  canonicalUrl: string;
}

export interface NativeAccountScopeInfo {
  serverKey: string;
  userId: string;
  scopeKey: string;
  storagePrefix: string;
}

export interface NativeAuthHeaderEntry {
  name: string;
  value: string;
}

export interface NativeRetrySchedule {
  shouldRetry: boolean;
  delayMs: number;
  attempt: number;
  terminal: boolean;
}

export interface NativeCallInviteSnapshot {
  stateJson: string;
  activeCallId: string;
  phase: string;
  changed: boolean;
}

export interface NativeMeetingCatalogResult {
  catalogJson: string;
  count: number;
  changed: boolean;
}

export interface NativePresenceWatchResult {
  presenceJson: string;
  changed: boolean;
}

export interface NativeDeviceCheckResult {
  passed: boolean;
  micReady: boolean;
  cameraReady: boolean;
  speakerReady: boolean;
  networkReady: boolean;
  summary: string;
}

export interface NativeUpdateManifestInfo {
  updateAvailable: boolean;
  forceUpdate: boolean;
  latestVersionName: string;
  latestVersionCode: number;
  downloadUrl: string;
  sha256Hex: string;
  releaseNotes: string;
  signatureVerified: boolean;
}

export interface NativeAutomationWsCallbacks {
  onCommand?: (requestId: string, method: string, paramsJson: string) => void;
}

export interface NativeCpuVideoPlane {
  data: ArrayBuffer;
  strideBytes: number;
  widthSamples: number;
  heightSamples: number;
}

export interface NativeVideoFrameInput {
  pixelFormat: KernelVideoFormat;
  width: number;
  height: number;
  rotationDegrees?: number;
  colorMatrix?: number;
  colorRange?: number;
  timestampUs?: number;
  planes: Array<NativeCpuVideoPlane>;
}

export interface NativeScreenCaptureConfig {
  width: number;
  height: number;
  fps: number;
  captureSystemAudio: boolean;
  audioSampleRate?: number;
  audioChannels?: number;
  displayId?: number;
  excludeWindowIds?: Array<number>;
}

export interface NativeRpcInvocation {
  requestId: string;
  callerIdentity: string;
  method: string;
  payload: string;
  responseTimeoutMs: number;
}

export interface NativeRpcReturnValue {
  rpcErrorCode?: number;
  payload?: string;
  error?: string;
  errorData?: string;
}

export interface NativeRpcCallResult {
  status: number;
  rpcErrorCode: number;
  payload: string;
  detail: string;
  errorData: string;
}

export interface NativeE2eeRatchetResult {
  status: number;
  key: ArrayBuffer | null;
}

export interface NativeRcPoint {
  status: number;
  x: number;
  y: number;
}

export interface NativeRcPeer {
  identity: string;
  generation: number;
  incarnation: number;
}

export interface NativeRcCapabilities {
  controllerStatus: number;
  hostStatus: number;
  controllerKeys: number;
}

export interface NativeRcProjection {
  state: number;
  reason: number;
  peer: string;
  request: string;
  grant: string;
  track: string;
  width: number;
  height: number;
  inputEpoch: number;
  inputPaused: boolean;
  controllerPaused: boolean;
  hosting: boolean;
  capabilities: NativeRcCapabilities;
}

export interface NativeRcScreenBinding {
  sourceKind: number;
  sourceId: number;
  physicalX: number;
  physicalY: number;
  physicalWidth: number;
  physicalHeight: number;
  sourceEpoch: number;
  shareSessionId: string;
}

export interface NativeRcSurfaceQueryResult {
  ok: boolean;
  binding?: NativeRcScreenBinding;
  track: string;
}

export interface NativeRcInputStatusResult {
  epoch: number;
  paused: boolean;
}

export interface NativeRcInput {
  kind: number;
  x: number;
  y: number;
  code: number;
  down: boolean;
  extended: boolean;
}

export interface NativeRcMessage {
  kind: number;
  request: string;
  grant: string;
  track: string;
  share: string;
  epoch: number;
  sequence: number;
  challenge: number;
  width: number;
  height: number;
  input: NativeRcInput;
  inputEpoch: number;
  paused: boolean;
}

export interface NativeRcRuntimeCallbacks {
  sendWire?: (peerIdentity: string, wire: Uint8Array) => boolean;
  peerCurrent?: (peerIdentity: string, generation: number, incarnation: number) => boolean;
  querySurface?: () => NativeRcSurfaceQueryResult | null;
  newId?: () => string;
  onProjection?: (projection: NativeRcProjection) => void;
  queryCapabilities?: () => NativeRcCapabilities;
  inputStart?: (binding: NativeRcScreenBinding) => boolean;
  inputSubmit?: (input: NativeRcInput, epoch: number) => boolean;
  inputPause?: (paused: boolean) => void;
  inputStatus?: () => NativeRcInputStatusResult;
  inputStop?: () => void;
}

export interface NativeChatParsedPacket {
  kind: number;
  isPrivate: boolean;
  toIdentity: string;
  messageId: string;
  text: string;
  seq: number;
  transferId: string;
  mediaType: string;
  fileName: string;
  totalSize: number;
  totalChunks: number;
  chunkIndex: number;
  chunkData: string;
  resumeVersion: number;
  fileHashHex: string;
  missingChunks: Array<number>;
}

export interface NativeParticipantIdentityKey {
  nativeRoomGeneration: number;
  incarnation: number;
  sid: string;
  identity: string;
}

export interface NativeInboundTransferKey {
  coordinatorSession: number;
  nativeRoomGeneration: number;
  participantIncarnation: number;
  encryptionRevision: number;
  wireTransferId: string;
}

export interface NativeAttachmentStep {
  status: number;
  failureCode: number;
  key: NativeInboundTransferKey;
  previousKey: NativeInboundTransferKey;
  uiTransferId: string;
  senderIdentity: string;
  senderName: string;
  mediaType: string;
  fileName: string;
  fileHashHex: string;
  totalSize: number;
  seq: number;
  progress: number;
  isPrivate: boolean;
  startedNow: boolean;
  hadActiveTransfer: boolean;
  recipientIdentity: string;
  completedBytes: Uint8Array | null;
}

export interface NativeAttachmentStepListResult {
  status: number;
  steps: Array<NativeAttachmentStep>;
}

export interface NativeAttachmentResumeRequest {
  key: NativeInboundTransferKey;
  uiTransferId: string;
  senderKey: NativeParticipantIdentityKey;
  requestJson: string;
}

export interface NativeAttachmentRecoveryResult {
  status: number;
  steps: Array<NativeAttachmentStep>;
  resumes: Array<NativeAttachmentResumeRequest>;
}

export interface NativeAttachmentFindKeyResult {
  status: number;
  key: NativeInboundTransferKey | null;
}

export interface NativeOutboundEnqueueResult {
  status: number;
  accepted: boolean;
  errorCode: string;
  messageId: string;
  transferId: string;
  fileHashHex: string;
  totalChunks: number;
  totalSize: number;
  seq: number;
  startPacketJson: string;
}

export interface NativeOutboundPollResult {
  status: number;
  action: number;
  messageId: string;
  transferId: string;
  mediaType: string;
  totalSize: number;
  progress: number;
  completed: boolean;
  packetJson: string;
  destinations: Array<string>;
}

export interface NativeOutboundResumeResult {
  status: number;
  queuedReplay: boolean;
  emitUnavailable: boolean;
  unavailablePacketJson: string;
  destinationIdentity: string;
}

export interface NativeOutboundCancelledItem {
  messageId: string;
  transferId: string;
  mediaType: string;
  totalSize: number;
}

export interface NativeOutboundCancelResult {
  status: number;
  cancelled: Array<NativeOutboundCancelledItem>;
}

export interface NativeCatalogBeginResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  generation: number;
}

export interface NativeCatalogCompleteResult {
  status: number;
  accepted: boolean;
  commitSnapshot: boolean;
  deferredDueToWrite: boolean;
  ignoredStale: boolean;
  clearLoading: boolean;
  pendingRefresh: boolean;
}

export interface NativeCatalogWriteBeginResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  writeId: number;
}

export interface NativeCatalogWriteCompleteResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  shouldRefreshUpcoming: boolean;
  shouldRefreshHistory: boolean;
}

export interface NativeCatalogActiveMeetingResult {
  status: number;
  meetingId: string;
  meetingCode: string;
}

export interface NativePresencePlanResult {
  status: number;
  shouldSend: boolean;
  fixedIds: Array<string>;
  viewportIds: Array<string>;
}

export interface NativeSessionStartConfig {
  sessionGeneration: number;
  startupMode: number;
  reconnectPolicy: number;
  audioRequirement: number;
  videoRequirement: number;
  encryptionRequired: boolean;
}

export interface NativeCallSessionMeta {
  e2eeRequired: boolean;
  encryptionPolicyKnown: boolean;
  timeoutSec: number;
  expiresAtMs: number;
  callId: string;
  meetingId: string;
  meetingTitle: string;
  mode: string;
  mediaType: string;
  callerUserId: string;
  callerNickname: string;
  calleeUserId: string;
  calleeNickname: string;
  state: string;
}

export interface NativeCallLiveKitMeta {
  e2eeRequired: boolean;
  url: string;
  token: string;
  meetingId: string;
}

export interface NativeCallTransitionResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  buffered: boolean;
  stateChanged: boolean;
  phase: number;
  authGeneration: number;
  callGeneration: number;
  staleEventCount: number;
  startRingtone: boolean;
  stopRingtone: boolean;
  startRingback: boolean;
  stopRingback: boolean;
  armTimeout: boolean;
  disarmTimeout: boolean;
  acquireEntryReservation: boolean;
  releaseEntryReservation: boolean;
  timeoutMs: number;
  emitIncoming: boolean;
  emitSilentMissed: boolean;
  emitAcceptedHandoff: boolean;
  matchedOutgoing: boolean;
  matchedIncoming: boolean;
  emitEnded: boolean;
  hasSession: boolean;
  hasLivekit: boolean;
  terminalReason: number;
  sendCancelCallId: string;
  sendRejectCallId: string;
  sendRejectReason: string;
  noticeCode: string;
  session: NativeCallSessionMeta | null;
  livekit: NativeCallLiveKitMeta | null;
}

interface NativeMediaIntentState {
  reconnectPolicy: number;
  activeInterrupts: number;
  micDesired: boolean;
  micEffective: boolean;
  micSuspendedBySystem: boolean;
  micAutoResumePermitted: boolean;
  camDesired: boolean;
  camEffective: boolean;
  camSuspendedBySystem: boolean;
  camAutoResumePermitted: boolean;
  shareActive: boolean;
  shareUserPaused: boolean;
  shareSystemPaused: boolean;
  shareEffectivePaused: boolean;
  shareAutoResumePermitted: boolean;
  shareQualityStatus: number;
  requestedShareQuality: number;
  effectiveShareQuality: number;
  staleEventCount: number;
  preferredCameraId: string;
  selectedCameraId: string;
}

export interface NativeMediaIntentSnapshot extends NativeMediaIntentState {
  sessionGeneration: number;
  shareQualityRevision: number;
}

export interface NativeMediaIntentSnapshotV2 extends NativeMediaIntentState {
  version: number;
  sessionGeneration: bigint;
  shareQualityRevision: bigint;
  micPrepState: number;
  camPrepState: number;
  micMuteRevision: bigint;
  appliedMicMuteRevision: bigint;
  camMuteRevision: bigint;
  appliedCamMuteRevision: bigint;
}

export interface NativeMediaIntentTransitionResult {
  status: number;
  accepted: boolean;
  actions: number;
  snapshot: NativeMediaIntentSnapshot;
}
