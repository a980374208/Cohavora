// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Native C++ NAPI declaration matching src/kernel_ohos_napi/ exports in libcohavora_ohos_napi.so.

export interface RawNapiBiometricPolicyInput {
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

export interface RawNapiBiometricPolicyDecision {
  loginMode: number;
  logoutMode: number;
  shouldAutoPromptBiometric: boolean;
  shouldInvalidateBiometricBinding: boolean;
  shouldShowEnrollPrompt: boolean;
  showPasswordFormAndBiometricCardOnly: boolean;
  shouldHideUnprotectedResume: boolean;
}

export interface RawNapiBiometricLogoutEffect {
  shouldRevokeServerToken: boolean;
  shouldClearSavedCredentials: boolean;
  shouldClearBiometricBinding: boolean;
  shouldSetLockedByUser: boolean;
  shouldStopEventStream: boolean;
  shouldUnbindPushToken: boolean;
}

export interface RawNapiOhosVerifiedManifest {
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

export interface RawNapiHapVerifyResult {
  ok: boolean;
  bundleName: string;
  versionCode: number;
  versionName: string;
  errorMessage: string;
}

export interface RawNapiPlatformIdentity {
  os: string;
  osVersion: string;
  deviceModel: string;
}

export interface RawNapiThemeValidationResult {
  ok: boolean;
  errorCode: string;
  error: string;
  name: string;
  tonePolicy?: number;
  backgroundRgb?: number;
  meanLuma?: number;
}

export interface RawNapiTlsTrustConfig {
  mode: number;
  caPem?: string;
  verifyFn?: (hostname: string, certChainDer: Array<Uint8Array>) => boolean;
}

export interface RawNapiKernelInitConfig {
  platformIdentity?: RawNapiPlatformIdentity;
  disableWebrtcInit?: boolean;
  tlsTrust?: RawNapiTlsTrustConfig;
}

export interface RawNapiKernelInitResult {
  status: number;
  runtime: Object | null;
}

export interface RawNapiVideoEncoderPreferenceResult {
  status: number;
  preference: string;
}

export interface RawNapiVideoEncoderCapsResult {
  status: number;
  ready: boolean;
  amfH264: boolean;
  amfH265: boolean;
  nvencH264: boolean;
  nvencH265: boolean;
  qsvH264: boolean;
  qsvH265: boolean;
  vaapiH264: boolean;
  videotoolboxH264: boolean;
  videotoolboxH265: boolean;
  ohosAvcodecH264: boolean;
  ohosAvcodecH265: boolean;
  ohosSwH264: boolean;
  ohosSwH265: boolean;
  ohosSwVp8: boolean;
  ohosSwVp9: boolean;
  ohosSwAv1: boolean;
  ohosOpenH264: boolean;
  ohosHwH264Name: string;
  ohosHwH265Name: string;
  ohosSwH264Name: string;
  ohosSwH265Name: string;
  ohosDecHwH264: boolean;
  ohosDecSwH264: boolean;
  ohosDecHwH265: boolean;
  ohosDecSwH265: boolean;
  ohosDecHwVp8: boolean;
  ohosDecHwVp9: boolean;
  ohosDecHwAv1: boolean;
  ohosDecHwH264Name: string;
  ohosDecHwH265Name: string;
}

export interface RawNapiRoomLifecycleCallbacks {
  onConnectionStateChanged?: (state: number) => void;
  onConnected?: () => void;
  onDisconnected?: (reasonCode: number, detail: string) => void;
  onReconnecting?: () => void;
  onReconnected?: () => void;
  onError?: (status: number, detail: string) => void;
}

export interface RawNapiRoomCreateResult {
  status: number;
  room: Object | null;
}

export interface RawNapiIceServer {
  urls: Array<string>;
  username?: string;
  credential?: string;
}

export interface RawNapiRtcConfig {
  iceServers?: Array<RawNapiIceServer>;
  iceTransportType?: number;
  continualGatheringPolicy?: number;
  forceRelay?: boolean;
}

export interface RawNapiConnectOptions {
  url: string;
  token: string;
  connectTimeoutMs?: number;
  autoSubscribe?: boolean;
  allowInsecureTransport?: boolean;
  signalingOnly?: boolean;
  adaptiveStream?: boolean;
  autoSubscribeDataTrack?: boolean;
  enablePacketTrailer?: boolean;
  rtcConfig?: RawNapiRtcConfig;
}

export interface RawNapiDataTrackSubscribeOptions {
  bufferSize?: number;
  targetFps?: number;
  maxPartialFrames?: number;
}

export interface RawNapiParticipantInfo {
  sid?: string;
  identity: string;
  name: string;
  isLocal: boolean;
  kind?: number;
}

export interface RawNapiRoomSidResult {
  status: number;
  sid: string;
}

export interface RawNapiRoomMetadataResult {
  status: number;
  metadata: string;
}

export interface RawNapiRoomGenerationResult {
  status: number;
  generation: number;
}

export interface RawNapiResolveTrackSidResult {
  status: number;
  trackSid: string;
}

export interface RawNapiRoomStats {
  pipelineLatencyV2Json?: string;
  timestampMs: number;
  nativeTimestampMs?: number;
  monotonicSampledMs?: number;
  statsCachedReport?: boolean;
  windowReady?: boolean;
  qualityTier?: number;
  rttMs: number;
  jitterMs: number;
  packetLossPercent: number;
  windowPacketLossPercent?: number;
  totalBytesSent: number;
  totalBytesReceived: number;
  uplinkKbps?: number;
  downlinkKbps?: number;
  availableOutgoingBitrateBps: number;
  inboundPacketsReceived: number;
  inboundPacketsLost: number;
  outboundPacketsSent: number;
  retransmittedPacketsSent: number;
  videoSendWidth: number;
  videoSendHeight: number;
  videoSendFps: number;
  videoRecvWidth: number;
  videoRecvHeight: number;
  videoRecvFps: number;
  videoFreezeCount: number;
  videoFramesDropped: number;
  audioJitterBufferDelayMs: number;
  windowAudioJitterBufferDelayMs?: number;
  windowAudioConcealmentPercent?: number;
  audioConcealedSamples: number;
  audioTotalSamples: number;
  powerEfficientEncoder: boolean;
  powerEfficientDecoder: boolean;
  peerConnectionCount: number;
  successfulPeerConnectionCount: number;
  videoEncoderImpl: string;
  videoDecoderImpl: string;
  videoSendCodec: string;
  videoRecvCodec: string;
  audioCodec: string;
  qualityLimitationReason: string;
  transportProtocol: string;
}

export interface RawNapiRoomStatsResult {
  status: number;
  stats: RawNapiRoomStats | null;
}

export interface RawNapiSourceCreateResult {
  status: number;
  source: Object | null;
}

export interface RawNapiVideoPlane {
  data: ArrayBuffer | Uint8Array;
  strideBytes: number;
  widthSamples: number;
  heightSamples: number;
}

export interface RawNapiVideoFrameInput {
  pixelFormat: number;
  width: number;
  height: number;
  rotationDegrees?: number;
  colorMatrix?: number;
  colorRange?: number;
  timestampUs?: number;
  planes: Array<RawNapiVideoPlane>;
}

export interface RawNapiRoomMediaCallbacks {
  onRemoteTrackSubscribed?: (
    participantIdentity: string,
    trackSid: string,
    kind: number,
    source: number,
    participantSid: string
  ) => void;
  onRemoteTrackUnsubscribed?: (
    participantIdentity: string,
    trackSid: string,
    kind: number,
    participantSid: string
  ) => void;
  deliverVideoFramesToJs?: boolean;
  deliverAudioFramesToJs?: boolean;
  onRemoteVideoFrame?: (
    participantIdentity: string,
    trackSid: string,
    frame: Object,
    participantSid: string
  ) => void;
  onRemoteAudioFrame?: (
    participantIdentity: string,
    trackSid: string,
    pcm16: Int16Array,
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
}

export interface RawNapiVoiceSelfAudioState {
  selfMuted: boolean;
  selfDeafened: boolean;
  preDeafenMuted: boolean;
}

export interface RawNapiVideoFrameMetadata {
  hasUserTimestampUs: boolean;
  userTimestampUs: number;
  hasFrameId: boolean;
  frameId: number;
  userData: Uint8Array | null;
}

export interface RawNapiVideoFrameMetadataInput {
  hasUserTimestampUs?: boolean;
  userTimestampUs?: number;
  hasFrameId?: boolean;
  frameId?: number;
  userData?: ArrayBuffer | Uint8Array | null;
}

export interface RawNapiEncodedVideoPacketInput {
  data: ArrayBuffer | Uint8Array;
  timestampUs?: number;
  rtpTimestamp?: number;
  isKeyFrame?: boolean;
  encodedWidth?: number;
  encodedHeight?: number;
  rotationDegrees?: number;
  metadata?: RawNapiVideoFrameMetadataInput | null;
}

export interface RawNapiEncodedVideoFeedback {
  requestKeyFrame: boolean;
  hasTargetBitrateBps: boolean;
  targetBitrateBps: number;
  hasTargetFps: boolean;
  targetFps: number;
}

export interface RawNapiEncodedVideoFeedbackResult {
  status: number;
  feedback: RawNapiEncodedVideoFeedback | null;
}

export interface RawNapiTokenEndpointOptions {
  url: string;
  method?: string;
  headersJson?: string;
  timeoutMs?: number;
  cacheRefreshMarginS?: number;
  allowInsecureTransport?: boolean;
}

export interface RawNapiPublishVideoOptions {
  source: number;
  fps?: number;
  maxBitrateBps?: number;
  trackName?: string;
  videoCodec?: string;
  simulcast?: boolean;
  frameMetadataFlags?: number;
  encoderBackend?: number;
}

export interface RawNapiPublishAudioOptions {
  source: number;
  trackName?: string;
  codec?: string;
  maxBitrateBps?: number;
  dtx?: boolean;
  red?: boolean;
}

export interface RawNapiRemoteMediaPlanConfig {
  videoBudget: number;
  defaultGridPageSize: number;
  sidebarLimit: number;
  coalesceWindowMs: number;
}

export interface RawNapiTrackTarget {
  participantIdentity?: string;
  publicationSid?: string;
  preferredSource?: number;
}

export interface RawNapiDetachedShareState {
  active?: boolean;
  visible?: boolean;
  minimized?: boolean;
  width?: number;
  height?: number;
  devicePixelRatio?: number;
  track?: RawNapiTrackTarget;
}

export interface RawNapiViewportIntent {
  viewRevision: number;
  layoutMode: number;
  speakerLayout: number;
  stageContent: number;
  page: number;
  pageSize: number;
  stageWidth: number;
  stageHeight: number;
  devicePixelRatio: number;
  remoteVideoEnabled: boolean;
  windowVisible: boolean;
  minimized: boolean;
  speakingOnly: boolean;
  localParticipantPresent: boolean;
  localScreenSharePresent: boolean;
  pinnedLocalTarget: number;
  pinned?: RawNapiTrackTarget;
  selectedShare?: RawNapiTrackTarget;
  detachedShare?: RawNapiDetachedShareState;
}

export interface RawNapiRoomDataCallbacks {
  onDataReceived?: (participantIdentity: string, topic: string, payload: Uint8Array, origin: number,
    participantSid: string) => void;
  onRemoteDataTrackPublished?: (
    participantIdentity: string,
    trackSid: string,
    trackName: string,
    usesE2ee: boolean,
    participantSid?: string
  ) => void;
  onRemoteDataTrackUnpublished?: (participantIdentity: string, trackSid: string, participantSid?: string) => void;
  onTextStreamReceived?: (
    participantIdentity: string,
    topic: string,
    streamId: string,
    text: string,
    participantSid: string
  ) => void;
  onTranscriptionSegment?: (
    speakerIdentity: string,
    segmentId: string,
    text: string,
    sourceText: string,
    language: string,
    timestampMs: number,
    isFinal: boolean,
    isTranslated: boolean,
    speakerSid?: string
  ) => void;
  onSipDtmfReceived?: (
    participantIdentity: string,
    code: number,
    digit: string
  ) => void;
}

export interface RawNapiDataPublishOptions {
  topic: string;
  reliable: boolean;
  destinationIdentities?: Array<string>;
}

export interface RawNapiWhiteboardDocIdResult {
  status: number;
  documentId: string;
}

export interface RawNapiWhiteboardConfig {
  documentId: string;
  localIdentity: string;
  authorityIdentity?: string;
  tickIntervalMs?: number;
}

export interface RawNapiWhiteboardProjection {
  sequence: number;
  state: number;
  canEdit: boolean;
  canAdmin: boolean;
  locked?: boolean;
  writersOpen?: boolean;
  hasContent: boolean;
  documentId: string;
  localIdentity: string;
  authorityIdentity: string;
  activePageId: string;
  activePageEpoch: number;
  interactionEpoch: number;
  snapshotJson: string;
}

export interface RawNapiWhiteboardCallbacks {
  onProjection?: (projection: RawNapiWhiteboardProjection) => void;
  onCommandRejected?: (commandId: string) => void;
}

export interface RawNapiWbPoint {
  x: number;
  y: number;
}

export interface RawNapiWbStroke {
  commandId: string;
  objectId: string;
  pageId: string;
  pageEpoch: number;
  interactionEpoch: number;
  colorArgb: number;
  width: number;
  points: Array<RawNapiWbPoint>;
}

export interface RawNapiWbCommand {
  commandKind: number;
  commandId: string;
  pageId?: string;
  pageEpoch?: number;
  interactionEpoch?: number;
  targetId?: string;
  objectId?: string;
  objectKind?: number;
  colorArgb?: number;
  width?: number;
  fontSize?: number;
  text?: string;
  points?: Array<RawNapiWbPoint>;
}

export interface RawNapiE2eeOptions {
  encryptionType: number;
  keyIndex: number;
  keyRingSize: number;
  sharedKeyMode?: boolean;
  sharedKey?: ArrayBuffer;
}

export interface RawNapiE2eeInnerStatus {
  backendAvailable: boolean;
  enabled: boolean;
  encryptionType: number;
  policyRevision: number;
  installEpoch: number;
  activeTrackCount: number;
  protectedTrackCount: number;
}

export interface RawNapiE2eeStatusResult {
  status: number;
  e2eeStatus: RawNapiE2eeInnerStatus | null;
}

export interface RawNapiXComponentStats {
  surfaceReady: boolean;
  activeSurfaces?: number;
  width: number;
  height: number;
  framesSubmitted: number;
  framesRendered: number;
  framesDropped: number;
  hwFrames: number;
  cpuFrames: number;
  completedOnCpu: number;
  lastFrameWidth: number;
  lastFrameHeight: number;
  lastRenderDurationUs: number;
}

export interface RawNapiScreenCaptureConfig {
  width: number;
  height: number;
  fps: number;
  captureSystemAudio: boolean;
  audioSampleRate?: number;
  audioChannels?: number;
  displayId?: number;
  excludeWindowIds?: Array<number>;
}

export interface RawNapiCameraCaptureConfig {
  width: number;
  height: number;
  fps: number;
  frontCamera: boolean;
}

export interface RawNapiMicCaptureConfig {
  sampleRate?: number;
  channels?: number;
  initialMuted?: boolean;
  enableHardware3A?: boolean;
}

export interface RawNapiCallInviteSnapshot {
  stateJson: string;
  activeCallId: string;
  phase: string;
  changed: boolean;
}

export interface RawNapiAttachmentValidation {
  valid: boolean;
  mimeType: string;
  sizeBytes: number;
  sha256Hex: string;
  base64Preview: string;
  errorMessage: string;
}

export interface RawNapiRecorderOptions {
  enableBackgroundThread?: boolean;
  frameMs?: number;
}

export interface RawNapiRecorderSnapshot {
  state: number;
  durationMs: number;
  dataBytesWritten: number;
  totalBytesWritten: number;
  droppedSamples: number;
}

export interface RawNapiRecorderSnapshotResult {
  status: number;
  snapshot: RawNapiRecorderSnapshot;
  filePath: string;
  lastError: string;
}

export interface RawNapiRcInput {
  kind: number;
  x: number;
  y: number;
  code: number;
  down: boolean;
  extended: boolean;
  keyEncoding?: number;
}

export interface RawNapiRcShaperBatchResult {
  status: number;
  items: Array<RawNapiRcInput>;
}

export interface RawNapiRcMessage {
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
  input: RawNapiRcInput;
  inputEpoch: number;
  paused: boolean;
}

export interface RawNapiRcWireResult {
  status: number;
  wire: Uint8Array | null;
}

export interface RawNapiRcDecodeResult {
  status: number;
  message: RawNapiRcMessage | null;
}

export interface RawNapiSessionStartConfig {
  sessionGeneration: number;
  startupMode: number;
  reconnectPolicy: number;
  audioRequirement: number;
  videoRequirement: number;
  encryptionRequired: boolean;
}

export interface RawNapiSessionSnapshot {
  sessionGeneration: number;
  nativeRoomGeneration: number;
  phase: number;
  startupOutcome: number;
  audioState: number;
  videoState: number;
  encryptionRequired: boolean;
  roomPresentable: boolean;
  startupCommitted: boolean;
  startupTerminal: boolean;
  listenOnly: boolean;
  reconnectPending: boolean;
  operationalReady: boolean;
  allowAutoResumeMediaAfterReconnect: boolean;
  staleEventCount: number;
}

export interface RawNapiSessionSnapshotResult {
  status: number;
  snapshot: RawNapiSessionSnapshot;
}

export interface RawNapiSessionTransitionResult {
  status: number;
  accepted: boolean;
  actions: number;
  snapshot: RawNapiSessionSnapshot;
}

interface RawNapiMediaIntentState {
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

export interface RawNapiMediaIntentSnapshot extends RawNapiMediaIntentState {
  sessionGeneration: number;
  shareQualityRevision: number;
}

export interface RawNapiMediaIntentSnapshotV2 extends RawNapiMediaIntentState {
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

export interface RawNapiMediaIntentTransitionResult {
  status: number;
  accepted: boolean;
  actions: number;
  snapshot: RawNapiMediaIntentSnapshot;
}

export interface RawNapiCallSessionMeta {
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

export interface RawNapiCallTransitionResult {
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
  session: RawNapiCallSessionMeta | null;
  livekit: RawNapiCallLiveKitMeta | null;
}

export interface RawNapiCatalogBeginResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  generation: number;
}

export interface RawNapiCatalogCompleteResult {
  status: number;
  accepted: boolean;
  commitSnapshot: boolean;
  deferredDueToWrite: boolean;
  ignoredStale: boolean;
  clearLoading: boolean;
  pendingRefresh: boolean;
}

export interface RawNapiPresencePlanResult {
  status: number;
  shouldSend: boolean;
  fixedIds: Array<string>;
  viewportIds: Array<string>;
}

export interface RawNapiMinutesLine {
  speaker: string;
  text: string;
  finalCaption: boolean;
  isCaption: boolean;
}

export interface RawNapiMinutesExtractResult {
  status: number;
  highlights: Array<number>;
  decisions: Array<number>;
  tasks: Array<number>;
}

export interface RawNapiFrameTraceConfig {
  mode: number;
  sampleIntervalMs?: number;
  diagnosticDurationMs?: number;
  maxBytesPerSec?: number;
  sfuTrailerStripVerified?: boolean;
  targetTrackSids?: Array<string>;
}

export interface RawNapiFrameTraceSnapshotResult {
  status: number;
  json: string;
}

export interface RawNapiFramePresentationReport {
  frameId: number;
  status: number;
  source: number;
  presentId?: number;
  presentRefreshCount?: number;
  syncRefreshCount?: number;
  presentedAtSteadyUs?: number;
  trackSid?: string;
}

export interface RawNapiUintBytesResult {
  status: number;
  bytes: number;
}

export interface RawNapiAudioOutputMutedResult {
  status: number;
  muted: boolean;
}

export interface RawNapiDataTrackSidResult {
  status: number;
  sid: string;
}

export interface RawNapiE2eeRatchetResult {
  status: number;
  key: Uint8Array | null;
}

export interface RawNapiRpcInvocation {
  requestId: string;
  callerIdentity: string;
  method: string;
  payload: string;
  responseTimeoutMs: number;
}

export interface RawNapiRpcReturnValue {
  rpcErrorCode?: number;
  payload?: string;
  error?: string;
  errorData?: string;
}

export interface RawNapiRecorderFlushResult {
  status: number;
  flushedFrames: number;
}

export interface RawNapiRcScreenBinding {
  sourceKind: number;
  sourceId: number;
  physicalX: number;
  physicalY: number;
  physicalWidth: number;
  physicalHeight: number;
  sourceEpoch: number;
  shareSessionId: string;
}

export interface RawNapiRcCapabilities {
  controllerStatus: number;
  hostStatus: number;
  controllerKeys: number;
}

export interface RawNapiRcProjection {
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
  capabilities: RawNapiRcCapabilities;
}

export interface RawNapiRcPeer {
  identity: string;
  generation: number;
  incarnation: number;
}

export interface RawNapiRcSurfaceQueryResult {
  ok: boolean;
  binding?: RawNapiRcScreenBinding;
  track: string;
}

export interface RawNapiRcInputStatusResult {
  epoch: number;
  paused: boolean;
}

export interface RawNapiRcRuntimeCallbacks {
  sendWire?: (peerIdentity: string, wire: Uint8Array) => boolean;
  peerCurrent?: (peerIdentity: string, generation: number, incarnation: number) => boolean;
  querySurface?: () => RawNapiRcSurfaceQueryResult | null;
  newId?: () => string;
  onProjection?: (projection: RawNapiRcProjection) => void;
  queryCapabilities?: () => RawNapiRcCapabilities;
  inputStart?: (binding: RawNapiRcScreenBinding) => boolean;
  inputSubmit?: (input: RawNapiRcInput, epoch: number) => boolean;
  inputPause?: (paused: boolean) => void;
  inputStatus?: () => RawNapiRcInputStatusResult;
  inputStop?: () => void;
}

export interface RawNapiRcPointResult {
  status: number;
  x: number;
  y: number;
}

export interface RawNapiEndpointEvaluateResult {
  status: number;
  canonicalUrl: string;
}

export interface RawNapiChatParsedPacket {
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

export interface RawNapiParticipantIdentityKey {
  nativeRoomGeneration: number;
  incarnation: number;
  sid: string;
  identity: string;
}

export interface RawNapiInboundTransferKey {
  coordinatorSession: number;
  nativeRoomGeneration: number;
  participantIncarnation: number;
  encryptionRevision: number;
  wireTransferId: string;
}

export interface RawNapiAttachmentStep {
  status: number;
  failureCode: number;
  key: RawNapiInboundTransferKey;
  previousKey: RawNapiInboundTransferKey;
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

export interface RawNapiAttachmentStepListResult {
  status: number;
  steps: Array<RawNapiAttachmentStep>;
}

export interface RawNapiAttachmentResumeRequest {
  key: RawNapiInboundTransferKey;
  uiTransferId: string;
  senderKey: RawNapiParticipantIdentityKey;
  requestJson: string;
}

export interface RawNapiAttachmentRecoveryResult {
  status: number;
  steps: Array<RawNapiAttachmentStep>;
  resumes: Array<RawNapiAttachmentResumeRequest>;
}

export interface RawNapiAttachmentFindKeyResult {
  status: number;
  key: RawNapiInboundTransferKey | null;
}

export interface RawNapiOutboundEnqueueResult {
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

export interface RawNapiOutboundPollResult {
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

export interface RawNapiOutboundResumeResult {
  status: number;
  queuedReplay: boolean;
  emitUnavailable: boolean;
  unavailablePacketJson: string;
  destinationIdentity: string;
}

export interface RawNapiOutboundCancelledItem {
  messageId: string;
  transferId: string;
  mediaType: string;
  totalSize: number;
}

export interface RawNapiOutboundCancelResult {
  status: number;
  cancelled: Array<RawNapiOutboundCancelledItem>;
}

export interface RawNapiMediaIntentSnapshotResult {
  status: number;
  snapshot: RawNapiMediaIntentSnapshot;
}

export interface RawNapiMediaIntentSnapshotResultV2 {
  status: number;
  snapshot: RawNapiMediaIntentSnapshotV2;
}

export interface RawNapiCallLiveKitMeta {
  e2eeRequired: boolean;
  url: string;
  token: string;
  meetingId: string;
}

export interface RawNapiCatalogWriteBeginResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  writeId: number;
}

export interface RawNapiCatalogWriteCompleteResult {
  status: number;
  accepted: boolean;
  ignoredStale: boolean;
  shouldRefreshUpcoming: boolean;
  shouldRefreshHistory: boolean;
}

export interface RawNapiCatalogActiveMeetingResult {
  status: number;
  meetingId: string;
  meetingCode: string;
}

export interface RawNapiRemoteMediaCatalogPublication {
  participantIdentity: string;
  participantSid: string;
  participantName: string;
  publicationSid: string;
  kind: number;
  source: number;
  muted: boolean;
  subscriptionAllowed: boolean;
  mediaAvailable: boolean;
  sourceWidth: number;
  sourceHeight: number;
}

export interface RawNapiRemoteMediaCallbacks {
  onPlanApplied?: (result: Object) => void;
  onCatalogChanged?: (
    nativeRoomGeneration: number,
    catalogRevision: number,
    publications: Array<RawNapiRemoteMediaCatalogPublication>
  ) => void;
}

export interface RawNapiVideoFrameView {
  pixelFormat: number;
  width: number;
  height: number;
  rotationDegrees: number;
  colorMatrix: number;
  colorRange: number;
  timestampUs: number;
  hasNativeDescriptor: boolean;
  planes: Array<RawNapiVideoPlane>;
}

export interface RawNapiMediaPackImportResult {
  status: number;
  packId: string;
}

export interface RawNapiMediaStringResult {
  status: number;
  value: string;
}

export interface RawNapiPlatform3aDirectiveResult {
  status: number;
  keepPlatformAec: boolean;
  disablePlatformNs: boolean;
  keepPlatformAgc: boolean;
}

export interface RawNapiAudioUplinkDiagnosticsResult {
  status: number;
  activeNsBackend: number;
  framesProcessed: number;
  framesFailed: number;
  framesBypassed: number;
  lockWaitP50Us: number;
  lockWaitP99Us: number;
  lockWaitMaxUs: number;
  frameTimeP50Us: number;
  frameTimeP99Us: number;
  frameTimeMaxUs: number;
  auxSinkP50Us: number;
  auxSinkP99Us: number;
  auxSinkMaxUs: number;
  pluginErrors: number;
  pluginFaulted: boolean;
}

export interface RawNapiDanmakuConfig {
  localIsHost: boolean;
  localIsCohost: boolean;
  localVisible: boolean;
  localIdentity: string;
  localDisplayName?: string;
  hostIdentity?: string;
}

export interface RawNapiDanmakuViewport {
  widthPx: number;
  heightPx: number;
  trackCount: number;
  safeTopInsetPx: number;
  durationMs: number;
}

export interface RawNapiDanmakuSendInput {
  style: number;
  colorIndex: number;
  sizeTier: number;
  text: string;
}

export interface RawNapiDanmakuSendResult {
  status: number;
  retryAfterMs: number;
}

export interface RawNapiDanmakuLaunchedItem {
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

export interface RawNapiDanmakuCallbacks {
  onItemLaunched?: (item: RawNapiDanmakuLaunchedItem) => void;
  onPolicyChanged?: (enabled: boolean, hostOnly: boolean, epoch: number, revision: number) => void;
}

export interface RawNapiPollConfig {
  localIsHost: boolean;
  localIsCohost: boolean;
  roomSid?: string;
  localIdentity: string;
  hostIdentity?: string;
}

export interface RawNapiPollCallbacks {
  onStateJson?: (stateJson: string, revision: number) => void;
  onAuthorityChanged?: (hostIdentity: string, localIsAuthority: boolean) => void;
}

export interface RawNapiPollExportResult {
  status: number;
  content: string;
}

export interface CohavoraOhosNapiModule {
  kernelAbiVersion(): number;
  kernelAbiTag(): string;
  kernelCapabilities(): number;
  kernelE2eeBackendAvailable(): boolean;
  kernelSetVideoEncoderPreference(preference: string): number;
  kernelSetTrustUserCa(trusted: boolean): number;
  kernelGetVideoEncoderPreference(): RawNapiVideoEncoderPreferenceResult;
  kernelGetVideoEncoderCapabilities(): RawNapiVideoEncoderCapsResult;
  kernelInit(config: RawNapiKernelInitConfig): RawNapiKernelInitResult;
  kernelShutdown(runtime: Object): void;

  roomCreate(runtime: Object, callbacks: RawNapiRoomLifecycleCallbacks): RawNapiRoomCreateResult;
  roomDestroy(room: Object): void;
  roomConnectAsync(
    room: Object,
    options: RawNapiConnectOptions,
    onComplete: (status: number, detail: string) => void
  ): number;
  roomDisconnectAsync(room: Object, onComplete: (status: number, detail: string) => void): number;
  roomConnectionState(room: Object): number;
  roomGetParticipants(room: Object): Array<RawNapiParticipantInfo>;
  roomHasRemoteParticipant(room: Object, identity: string, participantSid: string): boolean;
  roomGetSid(room: Object): RawNapiRoomSidResult;
  roomGetMetadata(room: Object): RawNapiRoomMetadataResult;
  roomGetSessionGeneration(room: Object): RawNapiRoomGenerationResult;
  roomResolveLocalTrackSid(room: Object, sidIn: string): RawNapiResolveTrackSidResult;
  roomAttachRecorder(room: Object, recorder: Object | null): number;
  roomGetStatsSnapshot(room: Object): Promise<RawNapiRoomStatsResult>;
  roomFillDirectTelemetryV4(room: Object, buffer: ArrayBuffer): number;
  roomFillDirectAudioLevelsV4(room: Object, buffer: ArrayBuffer): number;
  roomGetReliableBufferedAmount(room: Object): RawNapiUintBytesResult;
  roomSetFrameTraceConfig(room: Object, config: RawNapiFrameTraceConfig): number;
  roomGetFrameTraceSnapshot(room: Object): RawNapiFrameTraceSnapshotResult;
  roomReportFramePresentation(room: Object, report: RawNapiFramePresentationReport): number;

  videoSourceCreate(runtime: Object, width: number, height: number): RawNapiSourceCreateResult;
  videoSourcePushFrame(source: Object, frame: RawNapiVideoFrameInput): number;
  videoSourcePushFrameWithMetadata(
    source: Object,
    frame: RawNapiVideoFrameInput,
    metadata: RawNapiVideoFrameMetadataInput | null
  ): number;
  encodedVideoSourceCreate(
    runtime: Object,
    width: number,
    height: number,
    codec: string
  ): RawNapiSourceCreateResult;
  encodedVideoSourcePush(source: Object, packet: RawNapiEncodedVideoPacketInput): number;
  encodedVideoSourceTakeFeedback(source: Object): RawNapiEncodedVideoFeedbackResult;
  videoSourceMuteOnReconnect(source: Object): void;
  videoSourceDestroy(source: Object): void;

  audioSourceCreate(
    runtime: Object,
    sampleRate: number,
    channels: number,
    queueMs: number
  ): RawNapiSourceCreateResult;
  audioSourcePushPcm(
    source: Object,
    pcm: ArrayBuffer,
    samplesPerChannel: number,
    sampleRate: number,
    channels: number,
    timeoutMs: number
  ): number;
  audioSourceMuteOnReconnect(source: Object): void;
  audioSourceDestroy(source: Object): void;

  videoFrameGetView(frame: Object): RawNapiVideoFrameView | null;
  videoFrameGetMetadata(frame: Object): RawNapiVideoFrameMetadata | null;
  videoFrameCopyI420(frame: Object): Object | null;
  videoFrameRetain(frame: Object): Object | null;
  videoFrameRelease(frame: Object): void;

  roomSetMediaCallbacks(room: Object, callbacks: RawNapiRoomMediaCallbacks | null): number;
  roomSetRemoteAudioPcmEnabled(room: Object, enabled: boolean): number;
  roomSetParticipantVolume(room: Object, identity: string, volume: number): number;
  roomSetParticipantMuted(room: Object, identity: string, muted: boolean): number;
  roomPublishVideoTrackAsync(
    room: Object,
    source: Object,
    options: RawNapiPublishVideoOptions,
    onComplete: (status: number, trackSid: string, detail: string) => void
  ): number;
  roomPublishAudioTrackAsync(
    room: Object,
    source: Object,
    options: RawNapiPublishAudioOptions,
    onComplete: (status: number, trackSid: string, detail: string) => void
  ): number;
  roomUnpublishTrackAsync(
    room: Object,
    trackSid: string,
    onComplete: (status: number, detail: string) => void
  ): number;
  roomSetLocalTrackMutedAsync(
    room: Object,
    trackSid: string,
    muted: boolean,
    onComplete: (status: number, detail: string) => void
  ): number;
  roomSetLocalAudioMutedAsync(
    room: Object,
    source: Object,
    muted: boolean,
    onComplete: (status: number, detail: string) => void
  ): number;
  roomSetLocalVideoMutedAsync(
    room: Object,
    source: Object,
    muted: boolean,
    onComplete: (status: number, detail: string) => void
  ): number;

  roomConfigureRemoteMediaPlan(
    room: Object,
    config: RawNapiRemoteMediaPlanConfig,
    callbacks: RawNapiRemoteMediaCallbacks | null
  ): number;
  roomUpdateRemoteMediaPlanBudget(
    room: Object,
    config: RawNapiRemoteMediaPlanConfig
  ): number;
  roomSubmitViewportIntent(room: Object, intent: RawNapiViewportIntent): number;
  roomGetRemoteMediaPlanStatus(room: Object): Object;
  roomSetAudioOutputMuted(room: Object, muted: boolean): number;
  roomIsAudioOutputMuted(room: Object): RawNapiAudioOutputMutedResult;
  roomPublishDataTrackAsync(
    room: Object,
    name: string,
    onCompleted: (status: number, dataTrack: Object | null, detail: string) => void
  ): number;
  dataTrackTryPush(
    track: Object,
    data: ArrayBuffer | Uint8Array,
    hasTimestamp?: boolean,
    timestampUs?: number
  ): number;
  dataTrackSid(track: Object): RawNapiDataTrackSidResult;
  dataTrackUnpublish(track: Object): void;
  dataTrackDestroy(track: Object): void;
  roomSubscribeDataTrackAsync(
    room: Object,
    trackSid: string,
    options: RawNapiDataTrackSubscribeOptions | null,
    onFrame: ((
      participantIdentity: string,
      trackSid: string,
      payload: Uint8Array,
      hasTimestamp: boolean,
      timestampUs: number,
      participantSid: string,
      subscriptionId: bigint
    ) => void) | null,
    onClosed: ((trackSid: string, status: number, detail: string, participantIdentity: string,
      participantSid: string, subscriptionId: bigint) => void) | null,
    onCompleted: (status: number, stream: Object | null, detail: string) => void
  ): number;
  remoteDataTrackSubscriptionId(stream: Object): bigint;
  remoteDataTrackIsCurrent(stream: Object): boolean;
  remoteDataTrackSetPipelineOptions(stream: Object, maxPartialFrames: number): number;
  remoteDataTrackClose(stream: Object): void;
  remoteDataTrackDestroy(stream: Object): void;
  roomWhiteboardSetLocked(room: Object, locked: boolean): number;
  roomWhiteboardSetWritersOpen(room: Object, open: boolean): number;
  roomRegisterRpcMethod(
    room: Object,
    method: string,
    handler: (inv: RawNapiRpcInvocation) => RawNapiRpcReturnValue | string | undefined
  ): number;
  roomUnregisterRpcMethod(room: Object, method: string): number;
  roomPerformRpcAsync(
    room: Object,
    destinationIdentity: string,
    method: string,
    payload: string,
    responseTimeoutMs: number,
    onCompleted: (
      status: number,
      rpcErrorCode: number,
      payload: string,
      detail: string,
      errorData: string
    ) => void
  ): number;

  roomSetDataCallbacks(room: Object, callbacks: RawNapiRoomDataCallbacks | null): number;
  roomPublishData(
    room: Object,
    options: RawNapiDataPublishOptions,
    payload: ArrayBuffer | string
  ): number;
  roomSendText(room: Object, topic: string, text: string): number;
  roomPublishDtmf(
    room: Object,
    code: number,
    digit: string | null,
    destinationIdentities?: Array<string>
  ): number;
  roomPrepareCaptionAgent(room: Object): number;
  roomPublishAgentCaptionEx(
    room: Object,
    speaker: string,
    track: string,
    segment: string,
    text: string,
    language: string,
    isFinal: boolean,
    isTranslated: boolean,
    srcText: string,
    srcLang: string
  ): number;

  whiteboardDeriveDocumentId(meetingId: string, roomSid: string): RawNapiWhiteboardDocIdResult;
  roomWhiteboardConfigure(
    room: Object,
    config: RawNapiWhiteboardConfig,
    callbacks: RawNapiWhiteboardCallbacks | null
  ): number;
  roomWhiteboardSubmitStroke(room: Object, stroke: RawNapiWbStroke): number;
  roomWhiteboardSubmitCommand(room: Object, command: RawNapiWbCommand): number;
  roomWhiteboardRetire(room: Object): void;

  roomSetE2eeCallbacks(room: Object, callback: Object | null): number;
  roomE2eeEnable(room: Object, options: RawNapiE2eeOptions): number;
  roomE2eeSetSharedKey(room: Object, key: ArrayBuffer, keyIndex: number): number;
  roomE2eeRatchetSharedKey(room: Object, keyIndex: number): RawNapiE2eeRatchetResult;
  roomE2eeGetStatus(room: Object): RawNapiE2eeStatusResult;
  roomE2eeRecoverSharedKey(room: Object, key: ArrayBuffer, expectedGen: number): number;

  createInviteKey(room: Object | null, localKey: ArrayBuffer | Uint8Array | null): Object | null;
  destroyInviteKey(key: Object): void;
  inviteKeyRoomSid(key: Object): string | null;
  inviteKeyMessage(key: Object): Uint8Array | null;
  inviteKeyRespond(
    key: Object,
    fields: Array<string>,
    peer: Uint8Array,
    peerProof: Uint8Array | null
  ): Uint8Array | null;
  inviteKeyVerify(key: Object, fields: Array<string>, confirmation: Uint8Array): boolean;

  tokenSourceCreateEndpoint(
    runtime: Object,
    options: RawNapiTokenEndpointOptions
  ): RawNapiSourceCreateResult;
  tokenSourceFetchAsync(
    source: Object,
    requestOptionsJson: string | null,
    onComplete: (
      status: number,
      httpStatus: number,
      serverUrl: string,
      participantToken: string,
      participantName: string,
      roomName: string,
      detail: string
    ) => void
  ): number;
  tokenSourceInvalidate(source: Object): number;
  tokenSourceDestroy(source: Object): void;

  xcomponentBindTrackTarget(
    xcomponentId: string,
    room: Object | null,
    participantIdentity: string,
    trackSid: string,
    isLocalCamera?: boolean
  ): void;
  xcomponentBindVideoSource(
    xcomponentId: string,
    videoSource?: Object | null
  ): boolean;
  xcomponentSetFrameSizeCallback(
    xcomponentId: string,
    onSizeChanged: ((width: number, height: number) => void) | null
  ): void;
  attachXComponentSurface(componentId: string, surfaceId: string): boolean;
  attachVisualEffect(surfaceId: string, scene: number): number;
  configureVisualEffect(id: number, state: number, background: number, accent: number, density: number, mode: number): void;
  touchVisualEffect(id: number, x: number, y: number, active: boolean): void;
  detachVisualEffect(id: number): void;
  visualEffectReady(id: number): boolean;
  validateThemeZip(bytes: Uint8Array | ArrayBuffer): RawNapiThemeValidationResult;
  validateThemeShareCode(code: string): RawNapiThemeValidationResult;
  setCustomThemeZip(id: number, bytes: Uint8Array | ArrayBuffer): RawNapiThemeValidationResult;
  setCustomThemeShareCode(id: number, code: string): RawNapiThemeValidationResult;
  clearCustomTheme(id: number): void;
  setVisualEffectIdlePowerSave(enabled: boolean): void;
  resolveEffectiveTone(userTone: number, tonePolicy: number, bgRgb: number, meanLuma?: number): number;
  detachXComponentSurface(componentId: string): void;
  xcomponentSubmitVideoFrame(xcomponentId: string, frame: Object): boolean;
  xcomponentSubmitCpuFrame(xcomponentId: string, frame: RawNapiVideoFrameInput): boolean;
  xcomponentSubmitLocalCameraCpuFrame(frame: RawNapiVideoFrameInput): boolean;
  screenCaptureSetPaused(capture: Object, paused: boolean): void;
  screenCapturePresentPicker(capture: Object): boolean;
  screenCaptureUpdateVideoSpec(capture: Object, width: number, height: number, fps: number): boolean;
  cameraCaptureSetDisplayRotation(capture: Object, rotationDeg: number): void;
  cameraCaptureSwitchFacing(capture: Object, frontCamera: boolean): boolean;
  xcomponentUnbindTrackTarget(xcomponentId: string): void;
  xcomponentUnbindAllForRoom(room: Object): void;
  xcomponentUnregister(xcomponentId: string): void;
  xcomponentSetRenderOptions(xcomponentId: string, mirror: boolean, fitContain: boolean): void;
  xcomponentGetStats(xcomponentId: string): RawNapiXComponentStats;

  micCaptureCreate(
    config: RawNapiMicCaptureConfig,
    audioSource: Object | null,
    onStateChanged?: ((stateCode: number, detailCode: number) => void) | null
  ): Object | null;
  micCaptureStart(mic: Object): boolean;
  micCaptureStop(mic: Object): void;
  micCaptureDestroy(mic: Object): void;
  micCaptureIsRunning(mic: Object): boolean;
  micCaptureSetMuted(mic: Object, muted: boolean): void;
  micCaptureSetHardware3A(mic: Object, enabled: boolean): boolean;
  micCaptureGetAudioLevel(mic: Object): number;
  micCaptureAttachRecorder(mic: Object, recorder: Object | null): void;
  micCaptureAttachOfflineAsr(
    mic: Object,
    offlineAsr: Object | null,
    speakerIdentity: string,
    trackEpoch: string
  ): void;
  micCaptureSetPcm16kCallback(
    mic: Object,
    onPcm16k: ((pcm16kMono: ArrayBuffer) => void) | null
  ): void;

  screenCaptureCreate(
    config: RawNapiScreenCaptureConfig,
    videoSource: Object | null,
    audioSource: Object | null,
    previewXComponentId: string,
    onState: ((stateCode: number, errorCode: number) => void) | null
  ): Object | null;
  screenCaptureStart(capture: Object): boolean;
  screenCaptureStop(capture: Object): void;
  screenCaptureIsRunning(capture: Object): boolean;
  screenCaptureDestroy(capture: Object): void;

  cameraCaptureCreate(
    config: RawNapiCameraCaptureConfig,
    videoSource: Object | null,
    onState: ((stateCode: number, errorCode: number) => void) | null
  ): Object | null;
  cameraCaptureStart(capture: Object): boolean;
  cameraCaptureStop(capture: Object): void;
  cameraCaptureIsRunning(capture: Object): boolean;
  cameraCaptureDestroy(capture: Object): void;

  businessAbiVersion(): number;
  businessAbiTag(): string;
  recorderCreate(): Object | null;
  recorderDestroy(recorder: Object): void;
  recorderStart(recorder: Object, path: string, options: RawNapiRecorderOptions): number;
  recorderStop(recorder: Object): RawNapiRecorderSnapshotResult;
  recorderSetStateCallback(
    recorder: Object,
    onStateChanged: ((snapshot: RawNapiRecorderSnapshot, filePath: string, lastError: string) => void) | null
  ): number;
  recorderPause(recorder: Object): number;
  recorderResume(recorder: Object): number;
  recorderFlushPendingFrames(recorder: Object, maxFrames: number): RawNapiRecorderFlushResult;
  recorderFeedLocalPcm(
    recorder: Object,
    samples: ArrayBuffer,
    frames: number,
    rate: number,
    ch: number
  ): number;
  recorderFeedRemotePcm(
    recorder: Object,
    speakerKey: string,
    samples: ArrayBuffer,
    frames: number,
    rate: number,
    ch: number
  ): void;
  recorderIsActive(recorder: Object): boolean;
  recorderState(recorder: Object): number;
  recorderGetSnapshot(recorder: Object): RawNapiRecorderSnapshotResult;
  recorderBuildWavHeader(dataBytes: number): Uint8Array | null;
  recorderSanitizeMeetingId(raw: string): string;
  recorderBuildDefaultFilename(meetingId: string, timestamp: string): string;

  rcNowMs(): number;
  rcInputValid(input: RawNapiRcInput): boolean;
  rcAcceptsGrant(message: RawNapiRcMessage): boolean;
  rcMatchesGrantedSurface(grant: RawNapiRcMessage, candidate: RawNapiRcMessage): boolean;
  rcClassifyInputAdmission(
    expectedEpoch: number,
    incomingEpoch: number,
    pausedEpoch: number,
    inputEpoch: number
  ): number;
  rcClassifySequence(previousSequence: number, incomingSequence: number): number;
  rcNormalizePointer(
    x: number,
    y: number,
    left: number,
    top: number,
    width: number,
    height: number
  ): RawNapiRcPointResult;
  rcMapAbsolute(
    normX: number,
    normY: number,
    binding: RawNapiRcScreenBinding,
    viewportX: number,
    viewportY: number,
    viewportWidth: number,
    viewportHeight: number
  ): RawNapiRcPointResult;
  rcRuntimeCreate(callbacks: RawNapiRcRuntimeCallbacks): Object | null;
  rcRuntimeDestroy(runtime: Object): void;
  rcRuntimeState(runtime: Object): number;
  rcRuntimeRequest(runtime: Object, peer: RawNapiRcPeer, trackSid: string, nowMs: number): number;
  rcRuntimeConsent(runtime: Object, requestId: string, allow: boolean, nowMs: number): number;
  rcRuntimeActivate(runtime: Object, grantId: string, nowMs: number): number;
  rcRuntimeReceive(
    runtime: Object,
    message: RawNapiRcMessage,
    peer: RawNapiRcPeer,
    nowMs: number
  ): number;
  rcRuntimeInput(
    runtime: Object,
    input: RawNapiRcInput,
    grantId: string | null,
    nowMs: number,
    inputEpoch: number
  ): number;
  rcRuntimePause(runtime: Object, paused: boolean, grantId: string | null, nowMs: number): number;
  rcRuntimeTick(runtime: Object, nowMs: number): number;
  rcRuntimeStop(runtime: Object, reason: number): number;
  rcInputShaperCreate(): Object | null;
  rcInputShaperDestroy(shaper: Object): void;
  rcInputShaperReset(shaper: Object): void;
  rcInputShaperOffer(
    shaper: Object,
    input: RawNapiRcInput,
    nowMs: number,
    softBackpressure: boolean
  ): RawNapiRcShaperBatchResult;
  rcInputShaperFlush(
    shaper: Object,
    nowMs: number,
    softBackpressure: boolean
  ): RawNapiRcShaperBatchResult;
  annotationShouldProject(
    selectedOwner: string,
    selectedTrack: string,
    owner: string,
    track: string,
    previousRevision: number,
    revision: number,
    inVideo: boolean
  ): boolean;
  chatParseSha256HexStrict(hex: string): Uint8Array | null;
  chatParsePacket(rawJson: string | ArrayBuffer | Uint8Array, localIdentity: string): RawNapiChatParsedPacket | null;
  chatBuildTextJson(
    messageId: string,
    text: string,
    seq: number,
    isPrivate: boolean,
    toIdentity?: string
  ): string;
  chatBuildRecallJson(messageId: string, isPrivate: boolean, toIdentity?: string): string;
  chatBuildMediaUnavailableJson(wireTransferId: string): string;
  chatBuildMediaResumeJson(wireTransferId: string, missingChunks: Array<number>): string;
  chatTextDedupCreate(): Object | null;
  chatTextDedupDestroy(dedup: Object): void;
  chatTextDedupClear(dedup: Object): void;
  chatTextDedupTryAdmit(
    dedup: Object,
    coordinatorSession: number,
    nativeRoomGeneration: number,
    participantIncarnation: number,
    encryptionRevision: number,
    roomSid: string,
    senderIdentity: string,
    wireMsgId: string,
    nowMs: number
  ): boolean;
  chatFormatRemoteUiId(
    senderIdentity: string,
    wireMsgId: string,
    seq: number,
    localCounter: number
  ): string;
  chatCanRemoteRecall(
    actorIdentity: string,
    entryIsMine: boolean,
    entrySenderIdentity: string
  ): boolean;
  attachmentAssemblerCreate(): Object;
  attachmentAssemblerDestroy(assembler: Object): void;
  attachmentAssemblerActiveCount(assembler: Object): number;
  attachmentAssemblerTerminalCount(assembler: Object): number;
  attachmentAssemblerSetDeferCommit(assembler: Object, defer: boolean): void;
  attachmentAssemblerSetDeferCompletionCommit(assembler: Object, defer: boolean): void;
  attachmentAssemblerOnMediaPacketRaw(
    assembler: Object,
    coordinatorSession: number,
    encryptionRevision: number,
    senderKey: RawNapiParticipantIdentityKey,
    senderName: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): RawNapiAttachmentStepListResult;
  attachmentAssemblerOnMediaUnavailable(
    assembler: Object,
    coordinatorSession: number,
    encryptionRevision: number,
    senderKey: RawNapiParticipantIdentityKey,
    wireTransferId: string,
    nowMs: number
  ): RawNapiAttachmentStepListResult;
  attachmentAssemblerCancelTransfer(
    assembler: Object,
    uiTransferId: string,
    nowMs: number
  ): RawNapiAttachmentStepListResult;
  attachmentAssemblerCancelParticipantTransfers(
    assembler: Object,
    senderKey: RawNapiParticipantIdentityKey,
    nowMs: number
  ): RawNapiAttachmentStepListResult;
  attachmentAssemblerOnEncryptionChanged(assembler: Object): RawNapiAttachmentStepListResult;
  attachmentAssemblerClearAll(assembler: Object): RawNapiAttachmentStepListResult;
  attachmentAssemblerRestoreParticipantTransfers(
    assembler: Object,
    oldKey: RawNapiParticipantIdentityKey,
    newKey: RawNapiParticipantIdentityKey,
    nowMs: number
  ): RawNapiAttachmentStepListResult;
  attachmentAssemblerCommitCompletedTransfer(
    assembler: Object,
    key: RawNapiInboundTransferKey,
    nowMs: number
  ): void;
  attachmentAssemblerResetCompletionQueued(assembler: Object, key: RawNapiInboundTransferKey): void;
  attachmentAssemblerTickRecovery(
    assembler: Object,
    nowMs: number,
    force: boolean,
    participantIds: Array<string>,
    participantSids: Array<string>,
    validSenders: Array<string>,
    isActiveTransferFn?: (key: RawNapiInboundTransferKey, senderKey: RawNapiParticipantIdentityKey) => boolean
  ): RawNapiAttachmentRecoveryResult;
  attachmentAssemblerFindActiveKeyByUiId(
    assembler: Object,
    uiTransferId: string
  ): RawNapiAttachmentFindKeyResult;
  outboundQueueCreate(): Object;
  outboundQueueDestroy(queue: Object): void;
  outboundQueueEmpty(queue: Object): boolean;
  outboundQueuePendingCount(queue: Object): number;
  outboundQueueCacheCount(queue: Object): number;
  outboundQueueHasPendingPrimaryCommit(queue: Object, transferId?: string): boolean;
  outboundQueueClearPeerReplays(queue: Object, peerIdentity: string): void;
  outboundQueueEnqueue(
    queue: Object,
    messageId: string,
    mediaType: string,
    fileName: string,
    data: ArrayBuffer | Uint8Array,
    seq: number,
    recipientIdentity: string,
    authorizedRecipients: Array<string>,
    nowMs: number
  ): RawNapiOutboundEnqueueResult;
  outboundQueuePollNextPacket(
    queue: Object,
    nowMs: number,
    bufferedBytes: number,
    peers: Array<string>
  ): RawNapiOutboundPollResult;
  outboundQueueMarkCurrentPacketSent(queue: Object, nowMs: number): void;
  outboundQueueHandleResumeRequestRaw(
    queue: Object,
    senderIdentity: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): RawNapiOutboundResumeResult;
  outboundQueueCancelById(queue: Object, id: string): RawNapiOutboundCancelResult;
  outboundQueueRecallByTransferId(queue: Object, transferId: string): RawNapiOutboundCancelResult;
  outboundQueueClearAll(queue: Object): RawNapiOutboundCancelResult;
  outboundQueuePruneCache(queue: Object, nowMs: number): void;
  rcAcceptsGrant(message: RawNapiRcMessage): boolean;
  rcEncodeMessage(message: RawNapiRcMessage): RawNapiRcWireResult;
  rcDecodeMessage(wire: ArrayBuffer): RawNapiRcDecodeResult;
  annotationValidEnvelope(
    sender: string,
    owner: string,
    track: string,
    rev: number,
    inVid: boolean
  ): boolean;

  chatComputeSha256(data: ArrayBuffer): Uint8Array | null;
  chatFormatSha256HexLower(digest: ArrayBuffer | Uint8Array): string;
  chatEncodeBase64(data: ArrayBuffer): string;
  chatDecodeBase64Strict(encoded: string): Uint8Array | null;
  chatValidateAndHashFileSync(
    filePath: string,
    mimeType: string,
    maxBytes: number
  ): RawNapiAttachmentValidation;
  chatValidateAndHashFileAsync(
    filePath: string,
    mimeType: string,
    maxBytes: number
  ): Promise<RawNapiAttachmentValidation>;

  sessionLifecycleCreate(): Object | null;
  sessionLifecycleDestroy(lifecycle: Object): void;
  sessionLifecycleReset(lifecycle: Object): void;
  sessionLifecycleOnBatchMediaPublished(
    lifecycle: Object,
    sessionGeneration: number,
    nativeRoomGeneration?: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnBatchMediaFailed(
    lifecycle: Object,
    sessionGeneration: number,
    nativeRoomGeneration: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnTrackStartupResult(
    lifecycle: Object,
    sessionGeneration: number,
    trackKind: number,
    state: number,
    fatal: boolean
  ): RawNapiSessionTransitionResult;
  sessionLifecycleSnapshotGet(lifecycle: Object): RawNapiSessionSnapshotResult;
  sessionLifecycleBegin(
    lifecycle: Object,
    config: RawNapiSessionStartConfig
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnConnectFailed(
    lifecycle: Object,
    gen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnRoomConnected(
    lifecycle: Object,
    sessionGen: number,
    roomGen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnReconnecting(
    lifecycle: Object,
    gen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnReconnected(
    lifecycle: Object,
    sessionGen: number,
    roomGen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnCancelOrLeave(
    lifecycle: Object,
    gen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleOnDisconnected(
    lifecycle: Object,
    gen: number
  ): RawNapiSessionTransitionResult;
  sessionLifecycleCompleteTeardown(
    lifecycle: Object,
    gen: number
  ): RawNapiSessionTransitionResult;
  networkObservePath(prevPresence: number, currPresence: number, diffPath: boolean): number;

  mediaIntentCreate(): Object | null;
  mediaIntentDestroy(intent: Object): void;
  mediaIntentBeginSession(
    intent: Object,
    gen: number | bigint,
    policy: number,
    mic: boolean,
    cam: boolean,
    prefCam: string
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentSetUserMicDesired(
    intent: Object,
    gen: number,
    desired: boolean
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentSetUserCamDesired(
    intent: Object,
    gen: number,
    desired: boolean,
    hasPref: boolean,
    pref: string
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnPermissionDenied(
    intent: Object,
    gen: number,
    isVideo: boolean
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnShareStarted(
    intent: Object,
    gen: number,
    quality: number
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnShareStopped(intent: Object, gen: number): RawNapiMediaIntentTransitionResult;
  mediaIntentReset(intent: Object): void;
  mediaIntentSnapshotGet(intent: Object): RawNapiMediaIntentSnapshotResult;
  mediaIntentSnapshotGetV2(intent: Object): RawNapiMediaIntentSnapshotResultV2;
  mediaIntentMarkPrepState(intent: Object, gen: bigint, isVideo: boolean, state: number): RawNapiMediaIntentTransitionResult;
  mediaIntentOnMuteApplied(intent: Object, gen: bigint, isVideo: boolean, revision: bigint): RawNapiMediaIntentTransitionResult;
  mediaIntentOnSystemInterrupt(
    intent: Object,
    gen: number,
    reasons: number,
    pauseShare: boolean
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnSystemResume(
    intent: Object,
    gen: number,
    reasons: number
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnCameraDevicesChanged(
    intent: Object,
    gen: number,
    cameras: Array<string>,
    activeCameraId: string
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentSetUserSharePaused(
    intent: Object,
    gen: number,
    paused: boolean
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentRequestShareQuality(
    intent: Object,
    gen: number,
    quality: number
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnShareQualityResult(
    intent: Object,
    gen: number,
    revision: number,
    appliedQuality: number,
    qualityStatus: number
  ): RawNapiMediaIntentTransitionResult;
  mediaIntentOnReconnectStarted(intent: Object, gen: number): RawNapiMediaIntentTransitionResult;
  mediaIntentOnReconnected(intent: Object, gen: number): RawNapiMediaIntentTransitionResult;
  mediaIntentOnReconnectCompleted(intent: Object, gen: number): RawNapiMediaIntentTransitionResult;
  mediaIntentEndSession(intent: Object, gen: number): RawNapiMediaIntentTransitionResult;
  callInviteAuthGeneration(coord: Object): number;
  callInviteCallGeneration(coord: Object): number;
  callInviteStaleEventCount(coord: Object): number;
  callInviteCancelRequestedWhileStarting(coord: Object): boolean;
  callInviteComputeRingingTimeoutMs(meta: RawNapiCallSessionMeta, nowMs: number): number;
  callInviteBeginOutgoing(
    coord: Object,
    authGen: number,
    callerUserId: string,
    calleeUserId: string,
    inMeeting: boolean
  ): RawNapiCallTransitionResult;
  callInviteOnOutgoingStarted(
    coord: Object,
    authGen: number,
    callGen: number,
    ok: boolean,
    meta: RawNapiCallSessionMeta | null,
    nowMs: number,
    errorMessage: string
  ): RawNapiCallTransitionResult;
  callInviteBeginCancelOutgoing(coord: Object, authGen: number): RawNapiCallTransitionResult;
  callInviteOnCancelOutgoingFinished(
    coord: Object,
    authGen: number,
    callGen: number,
    ok: boolean,
    errorMessage: string
  ): RawNapiCallTransitionResult;
  callInviteOnOutgoingTimeout(
    coord: Object,
    authGen: number,
    callGen: number
  ): RawNapiCallTransitionResult;
  callInviteBeginAcceptIncoming(coord: Object, authGen: number): RawNapiCallTransitionResult;
  callInviteOnIncomingAccepted(
    coord: Object,
    authGen: number,
    callGen: number,
    ok: boolean,
    meta: RawNapiCallSessionMeta | null,
    livekit: RawNapiCallLiveKitMeta | null,
    errorMessage: string
  ): RawNapiCallTransitionResult;
  callInviteRejectIncoming(coord: Object, authGen: number): RawNapiCallTransitionResult;
  callInviteOnIncomingTimeout(
    coord: Object,
    authGen: number,
    callGen: number
  ): RawNapiCallTransitionResult;
  callInviteCompleteMeetingHandoff(
    coord: Object,
    authGen: number,
    callGen: number
  ): RawNapiCallTransitionResult;

  callInviteCreate(): Object | null;
  callInviteDestroy(coord: Object): void;
  callInvitePhase(coord: Object): number;
  callInviteSetAuthGeneration(coord: Object, authGen: number): RawNapiCallTransitionResult;
  callInviteApplyStreamEvent(
    coord: Object,
    authGen: number,
    kind: number,
    sessionMeta: RawNapiCallSessionMeta | null,
    livekitMeta: Object | null,
    nowMs: number,
    inMeeting: boolean
  ): RawNapiCallTransitionResult;
  callInviteReduceJson(
    coord: Object,
    eventJson: string,
    nowMs: number,
    localInMeeting?: boolean
  ): RawNapiCallInviteSnapshot;

  catalogCreate(): Object | null;
  catalogDestroy(coord: Object): void;
  catalogBeginUpcomingRefresh(coord: Object, authGen: number): RawNapiCatalogBeginResult;
  catalogCompleteUpcomingRefresh(
    coord: Object,
    authGen: number,
    listGen: number,
    ok: boolean
  ): RawNapiCatalogCompleteResult;
  catalogNormalizeMeetingId(rawMeetingId: string): string;
  catalogMatchesActiveMeeting(
    activeId: string,
    activeCode: string,
    idA: string,
    codeA: string,
    idB: string,
    codeB: string
  ): boolean;
  catalogResetForAuthGeneration(coord: Object, authGen: number): void;
  catalogAuthGeneration(coord: Object): number;
  catalogUpcomingGeneration(coord: Object): number;
  catalogHistoryGeneration(coord: Object): number;
  catalogInFlightWriteCount(coord: Object): number;
  catalogUpcomingRefreshPending(coord: Object): boolean;
  catalogStaleResponseCount(coord: Object): number;
  catalogBeginHistoryRefresh(coord: Object, authGen: number): RawNapiCatalogBeginResult;
  catalogCompleteHistoryRefresh(
    coord: Object,
    authGen: number,
    listGen: number,
    ok: boolean
  ): RawNapiCatalogCompleteResult;
  catalogBeginDetailRefresh(coord: Object, authGen: number, meetingId: string): RawNapiCatalogBeginResult;
  catalogCompleteDetailRefresh(
    coord: Object,
    authGen: number,
    meetingId: string,
    detailGen: number,
    ok: boolean
  ): RawNapiCatalogCompleteResult;
  catalogBeginWrite(coord: Object, authGen: number): RawNapiCatalogWriteBeginResult;
  catalogCompleteWrite(
    coord: Object,
    authGen: number,
    writeId: number,
    ok: boolean,
    alsoRefreshHistory: boolean
  ): RawNapiCatalogWriteCompleteResult;
  catalogSetActiveMeeting(
    coord: Object,
    authGen: number,
    meetingId: string,
    meetingCode: string
  ): boolean;
  catalogGetActiveMeeting(coord: Object): RawNapiCatalogActiveMeetingResult;

  presenceCreate(): Object | null;
  presenceDestroy(coord: Object): void;
  presenceReset(coord: Object, authGen: number): void;
  presenceSetFixedIds(
    coord: Object,
    authGen: number,
    ids: Array<string>,
    connected: boolean
  ): RawNapiPresencePlanResult;
  presenceSetViewportIds(
    coord: Object,
    authGen: number,
    src: number,
    ids: Array<string>,
    nowMs: number
  ): number;
  presenceAuthGeneration(coord: Object): number;
  presenceClearViewportSource(
    coord: Object,
    authGen: number,
    src: number,
    nowMs: number
  ): number;
  presenceNextDueDelayMs(coord: Object, nowMs: number): number;
  presenceFlushIfDue(
    coord: Object,
    authGen: number,
    nowMs: number,
    connected: boolean,
    force: boolean
  ): RawNapiPresencePlanResult;
  presenceOnStreamConnected(coord: Object, authGen: number): RawNapiPresencePlanResult;
  presenceOnStreamDisconnected(coord: Object, authGen: number): void;
  accountEvaluateSavedSession(
    biometricEnabled: boolean,
    hasToken: boolean,
    autoLogin: boolean,
    allowedAfterLogout: boolean
  ): number;
  accountValidatePasswordUpdate(
    currentPassword: string,
    newPassword: string,
    confirmPassword: string
  ): number;
  authCanRetryWithoutResponse(path: string): boolean;
  updateManifestAuthenticate(
    envelope: ArrayBuffer | Uint8Array,
    publicKey: ArrayBuffer | Uint8Array
  ): Uint8Array | null;
  updateAuthenticateOhosManifest(
    envelope: ArrayBuffer | Uint8Array,
    publicKey: ArrayBuffer | Uint8Array,
    expectedBundleName: string,
    preferredAbi: string,
    currentVersionCode: number,
    nowEpochSec: number,
    allowDebugHttp?: boolean
  ): RawNapiOhosVerifiedManifest | null;
  updateVerifyHapArchive(
    hapPath: string,
    expectedSize: number,
    expectedSha256Hex: string,
    expectedBundleName: string,
    expectedVersionName: string,
    expectedVersionCode: number,
    minInstalledVersionCode: number,
    expectedAbi: string,
    requireSigningBlock: boolean,
    expectedSignerSha256?: string
  ): Promise<RawNapiHapVerifyResult>;

  accountServiceScope(endpoint: string, account: string): string;
  authClassifyCredentialRejection(code: number): number;
  authClassifyRejectionV2(httpStatus: number, businessCode: number, reason: string): number;
  authCanReplayAfterRefresh(path: string): boolean;
  authNextProactiveRefreshDelayMs(
    clientNowMs: number,
    serverClockOffsetMs: number,
    accessIssuedAtMs: number,
    accessExpiresAtMs: number,
    jitterPermille: number
  ): number;
  authDecideRecoveryAction(
    rejectionV2: number,
    refreshTransportFailed: boolean,
    hasRefreshToken: boolean
  ): number;
  eventsRetryDelayMs(
    initialMs: number,
    maxMs: number,
    attempt: number,
    jitterPermille: number
  ): number;
  biometricPolicyEvaluate(
    input: RawNapiBiometricPolicyInput
  ): RawNapiBiometricPolicyDecision;
  biometricPolicyOnLogoutChoice(
    biometricProtected: boolean,
    choice: number
  ): RawNapiBiometricLogoutEffect;
  biometricPolicyOnServerRejection(
    rejectionV2: number
  ): RawNapiBiometricLogoutEffect;

  prejoinEvaluateDeviceCheck(
    observed: number,
    ageMs: number,
    sameDevice: boolean,
    available: boolean
  ): number;
  prejoinDeviceCheckStatusName(status: number): string;
  minutesExtract(
    lines: Array<RawNapiMinutesLine>,
    maxHighlights: number,
    maxTasks: number
  ): RawNapiMinutesExtractResult;
  ed25519Verify(
    payload: ArrayBuffer | Uint8Array,
    sig: ArrayBuffer | Uint8Array,
    pk: ArrayBuffer | Uint8Array
  ): number;

  automationWsIsSupported(): boolean;
  automationWsCreate(): Object | null;
  automationWsStart(
    server: Object,
    port: number,
    secret: string,
    readyFile: string,
    onRequest: (request: Object, requestType: string, requestDataJson: string) => void
  ): number;
  automationWsCompleteRequest(
    request: Object,
    ok: boolean,
    statusCode: number,
    comment: string,
    responseJson: string
  ): number;
  automationWsBoundPort(server: Object): number;
  automationWsPublishEvent(
    server: Object,
    subBit: number,
    eventType: string,
    eventJson?: string
  ): number;
  automationWsStop(server: Object): void;
  automationWsDestroy(server: Object): void;

  offlineAsrIsBackendAvailable(): boolean;
  offlineAsrCreate(
    modelPath: string,
    language: string,
    onCaption: (
      speaker: string,
      track: string,
      segmentId: string,
      text: string,
      language: string,
      isFinal: boolean
    ) => void
  ): Object | null;
  offlineAsrCreateReady(
    modelPath: string,
    language: string,
    onCaption: (
      speaker: string,
      track: string,
      segmentId: string,
      text: string,
      language: string,
      isFinal: boolean
    ) => void
  ): Promise<Object | null>;
  offlineAsrOfferPcm(
    engine: Object,
    speaker: string,
    track: string,
    pcm: ArrayBuffer,
    sampleRate: number,
    channels: number
  ): boolean;
  offlineAsrDestroy(engine: Object): void;

  endpointEvaluate(rawUrl: string, debugHttp: boolean): RawNapiEndpointEvaluateResult;
  endpointIsSameOrigin(baseUrl: string, targetUrl: string): boolean;
  endpointBuildWsUrl(baseUrl: string, sinceSeq: number): string;
  redactUrl(rawUrl: string): string;
  redactLogText(rawText: string): string;
  omClassifyError(
    failureLayer: number,
    clientCode: number,
    businessCode: number,
    rawMessage: string,
    forceTokenExpired: boolean
  ): number;
  annotationPacketEncodeJson(inputJson: string): string;
  annotationPacketDecodeJson(senderIdentity: string, rawJson: string): string;
  moderationEncodeJson(
    command: number,
    senderIdentity: string,
    targetIdentity: string,
    valueBool: boolean,
    timestampMs: number
  ): string;
  moderationDecodeJson(rawJson: string, fallbackTimestampMs: number): string;
  moderationEncodeStreamOperate(
    operatorUserId: string,
    targetUserIds: Array<string>,
    hasCamera: boolean,
    cameraOn: boolean,
    hasMic: boolean,
    micOn: boolean
  ): ArrayBuffer;
  moderationDecodeStreamOperateLocal(payload: ArrayBuffer | Uint8Array, localUserId: string): string;
  moderationEncodeHandJson(raised: boolean): string;
  moderationDecodeHandJson(rawJson: string): number;
  moderationParseRoomAuthorityJson(rawMetadataJson: string): string;
  moderationAuthorizeAction(
    originIsServer: boolean,
    senderIdentity: string,
    claimedOperatorId: string,
    targetIdentity: string,
    effectiveHostId: string,
    coHostIds: Array<string>,
    actionKind: number
  ): boolean;
  moderationDecodeNotifyJson(payload: ArrayBuffer | Uint8Array, localUserId: string): string;
  moderationClassifyDisconnectJson(rawReasonCode: number, rawMessage: string): string;
  transcriptAggregatorCreate(maxEntries: number): Object;
  transcriptAggregatorDestroy(handle: Object): void;
  transcriptAggregatorClear(handle: Object): void;
  transcriptAggregatorIngestNative(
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
  ): boolean;
  transcriptAggregatorEntriesJson(handle: Object): string;
  buildUiNavigationGuide(platform: number, labelsJson: string, showConsoleButton: boolean): string;
  buildClientPreferencesUiDetails(platform: number, rawPrefsJson: string, labelsJson: string): string;
  followupBuildSystemPrompt(): string;
  followupFilterCreate(): Object | null;
  followupFilterDestroy(handle: Object): void;
  followupFilterReset(handle: Object): void;
  followupFilterFeed(handle: Object, utf8Delta: string): string;
  followupFilterFlushJson(handle: Object): string;
  followupEngineCreate(): Object | null;
  followupEngineDestroy(handle: Object): void;
  followupEngineClear(handle: Object): void;
  followupEngineRecordTool(handle: Object, turnGen: number, toolId: string, argsJson: string, resultJson: string): void;
  followupEngineEvaluateJson(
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
  ): string;
  followupEngineRecordEvent(handle: Object, itemId: string, eventKind: number): void;
  followupEngineValidateClick(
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
  ): boolean;

  mediaPluginRegisterPackDir(runtime: Object, dirPath: string): number;
  mediaPluginImportChvpack(
    runtime: Object,
    chvpackPath: string,
    requireE2eeSignature: boolean
  ): RawNapiMediaPackImportResult;
  mediaPluginListCatalogJson(runtime: Object): RawNapiMediaStringResult;
  mediaPluginGetSchemaJson(runtime: Object, pluginId: string): RawNapiMediaStringResult;
  mediaPluginSetActive(
    runtime: Object,
    pluginId: string,
    active: boolean,
    e2eeRequired: boolean
  ): number;
  mediaPluginSetE2eeRequired(runtime: Object, e2eeRequired: boolean): number;
  videoEffectSetConfigJson(runtime: Object, configJson: string): number;
  videoEffectGetConfigJson(runtime: Object): RawNapiMediaStringResult;
  videoEffectAttachSource(runtime: Object, source: Object): number;
  videoEffectDetachSource(runtime: Object, source: Object): number;
  mediaPluginConfigurePackDownload(
    runtime: Object,
    packId: string,
    downloadUrl: string,
    destChvpackPath: string
  ): number;
  mediaPluginTriggerPackDownload(runtime: Object, packId?: string): number;
  mediaPluginSetPackDownloadHandler(
    handler: ((requestId: number, downloadUrl: string, destPath: string) => void) | null
  ): number;
  mediaPluginIsPackDownloadCancelled(requestId: number): boolean;
  mediaPluginCompletePackDownload(requestId: number, ok: boolean, errorMessage: string): void;
  videoEffectSetBackgroundRgba(
    runtime: Object,
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number,
    sourceKey?: string
  ): number;
  videoEffectSetLutRgba(
    runtime: Object,
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number
  ): number;
  videoEffectGetDiagnosticsJson(runtime: Object): RawNapiMediaStringResult;
  audioDenoiseSetMode(
    source: Object,
    mode: number,
    pluginId?: string,
    optionsJson?: string
  ): number;
  audioDenoiseGet3aDirective(source: Object): RawNapiPlatform3aDirectiveResult;
  audioSourceGetDiagnostics(source: Object): RawNapiAudioUplinkDiagnosticsResult;

  roomDanmakuConfigure(
    room: Object,
    config: RawNapiDanmakuConfig,
    callbacks?: RawNapiDanmakuCallbacks | null
  ): number;
  roomDanmakuUpdateViewport(room: Object, viewport: RawNapiDanmakuViewport): number;
  roomDanmakuSend(room: Object, input: RawNapiDanmakuSendInput): RawNapiDanmakuSendResult;
  roomDanmakuSetPolicy(room: Object, enabled: boolean, hostOnly: boolean): number;
  roomDanmakuSetLocalVisible(room: Object, visible: boolean): number;
  roomDanmakuOnLocalChat(room: Object, messageId: string, text: string): number;
  roomDanmakuSetAuthority(room: Object, hostIdentity: string, localIsCohost: boolean): number;
  roomDanmakuRetire(room: Object): void;

  roomPollConfigure(
    room: Object,
    config: RawNapiPollConfig,
    callbacks?: RawNapiPollCallbacks | null
  ): number;
  roomPollSetAuthority(room: Object, hostIdentity: string, localIsCohost: boolean): number;
  roomPollCreateAsync(
    room: Object,
    createJson: string,
    onDone?: ((status: number, pollId: string, safeDetail: string) => void) | null
  ): number;
  roomPollCastVoteAsync(
    room: Object,
    pollId: string,
    optionIndices: Array<number>,
    onDone?: ((status: number, pollId: string, safeDetail: string) => void) | null
  ): number;
  roomPollManageAsync(
    room: Object,
    pollId: string,
    actionKind: number,
    onDone?: ((status: number, pollId: string, safeDetail: string) => void) | null
  ): number;
  roomPollRequestDetailAsync(
    room: Object,
    pollId: string,
    onDone?: ((status: number, pollId: string, detailJson: string, safeDetail: string) => void) | null,
    offset?: number
  ): number;
  roomPollExportSnapshot(
    room: Object,
    pollId: string,
    format: number
  ): RawNapiPollExportResult;
  roomPollRetire(room: Object): void;
  inflateZlibUtf8(data: Uint8Array | ArrayBuffer): string;

  workspaceModeFromString(modeStr: string): number;
  workspaceModeToString(mode: number): string;
  workspaceModeNeedsRestart(activeMode: number, configuredMode: number): boolean;
  guildBuildTemplatesCatalogJson(langCode: string): string;
  guildPlanMessageHistoryJson(requestJson: string): string;
  guildBuildWatchFrameJson(guildIds: Array<string>): string;
  guildVoiceToggleMicMute(
    stateOrSelfMuted: RawNapiVoiceSelfAudioState | boolean,
    selfDeafened?: boolean,
    preDeafenMuted?: boolean
  ): RawNapiVoiceSelfAudioState;
  guildVoiceToggleDeafen(
    stateOrSelfMuted: RawNapiVoiceSelfAudioState | boolean,
    selfDeafened?: boolean,
    preDeafenMuted?: boolean
  ): RawNapiVoiceSelfAudioState;
  guildClampParticipantVolumePercent(pct: number): number;
  guildParticipantVolumeToLinearGain(pct: number): number;
  guildLinearGainToParticipantVolume(gain: number): number;
  guildApplyParticipantGainPcm16(
    pcmBuffer: ArrayBuffer | Int16Array | Uint8Array,
    pct: number,
    locallyMuted?: boolean
  ): boolean;
  guildIsSupportedDndDuration(durationMinutes: number): boolean;
  guildComputeDndMuteUntilMs(durationMinutes: number, nowMs: number): number;
  guildIsDndMutedAt(muteUntilMs: number, nowMs: number): boolean;
  eventStreamClassifyFrameType(typeName: string): number;
}

declare const nativeKernel: CohavoraOhosNapiModule;
export default nativeKernel;
