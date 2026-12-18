// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum QosTier {
  UNKNOWN = -1,
  EXCELLENT = 0,
  GOOD = 1,
  FAIR = 2,
  POOR = 3,
  CRITICAL = 4
}

export interface PipelineStageMetric {
  ms: number;
  availability: string;
  reason: string;
  sampleCount?: number;
  resolutionUs?: number;
}

export interface PipelineLatencySample {
  trackSid: string;
  local: boolean;
  captureMs: number;
  encodeMs: number;
  sendQueueMs: number;
  linkRttMs: number;
  networkRttEstimateMs: number;
  assemblyMs: number;
  jitterBufferMs: number;
  decodeMs: number;
  renderMs: number;
  renderDrawMs: number;
  audioPlayoutMs: number;
  trackIndex?: number;
  trackRef?: string;
  captureOverwrittenTotal?: number;
  remoteAgeMs?: number;
  stages?: Record<string, PipelineStageMetric>;
}

export interface QosMetricsSnapshot {
  pipelineLatencyV2?: Array<PipelineLatencySample>;
  audioPlayoutMs?: number;
  audioPlayoutStage?: PipelineStageMetric;
  timestampMs: number;
  rttMs: number;
  jitterMs: number;
  packetLossPct: number;
  outboundBitrateKbps: number;
  inboundBitrateKbps: number;
  availableSendBitrateKbps: number;
  encodeFps: number;
  decodeFps: number;
  frameWidth: number;
  frameHeight: number;
  tier: QosTier;
  windowReady?: boolean;
  statsCachedReport?: boolean;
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
  audioConcealedSamples?: number;
  audioTotalSamples?: number;
  audioConcealmentPct?: number;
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

export function createEmptyQosSnapshot(): QosMetricsSnapshot {
  return {
    timestampMs: 0,
    rttMs: -1,
    jitterMs: -1,
    packetLossPct: -1,
    outboundBitrateKbps: -1,
    inboundBitrateKbps: -1,
    availableSendBitrateKbps: -1,
    encodeFps: 0,
    decodeFps: 0,
    frameWidth: 0,
    frameHeight: 0,
    tier: QosTier.UNKNOWN,
    windowReady: false,
    statsCachedReport: false,
    audioPlayoutMs: -1,
    inboundPacketsReceived: 0,
    inboundPacketsLost: 0,
    outboundPacketsSent: 0,
    retransmittedPacketsSent: 0,
    videoSendWidth: 0,
    videoSendHeight: 0,
    videoRecvWidth: 0,
    videoRecvHeight: 0,
    videoFreezeCount: 0,
    videoFramesDropped: 0,
    audioJitterBufferDelayMs: -1,
    audioConcealedSamples: 0,
    audioTotalSamples: 0,
    audioConcealmentPct: -1,
    powerEfficientEncoder: false,
    powerEfficientDecoder: false,
    videoEncoderImpl: '',
    videoDecoderImpl: '',
    videoSendCodec: '',
    videoRecvCodec: '',
    audioCodec: '',
    qualityLimitationReason: '',
    transportProtocol: '',
    peerConnectionCount: 0,
    successfulPeerConnectionCount: 0
  };
}

export enum FrameTraceModeUi {
  OFF = 0,
  NORMAL = 1,
  DIAGNOSTIC = 2
}

export function frameTraceModeWireName(mode: FrameTraceModeUi): string {
  if (mode === FrameTraceModeUi.NORMAL) {
    return 'normal';
  }
  if (mode === FrameTraceModeUi.DIAGNOSTIC) {
    return 'diagnostic';
  }
  return 'off';
}

export function parseFrameTraceModeName(name: string): FrameTraceModeUi | null {
  const norm: string = name.trim().toLowerCase();
  if (norm === 'off') {
    return FrameTraceModeUi.OFF;
  }
  if (norm === 'normal') {
    return FrameTraceModeUi.NORMAL;
  }
  if (norm === 'diagnostic') {
    return FrameTraceModeUi.DIAGNOSTIC;
  }
  return null;
}

export function frameTraceModeFromWire(raw: number): FrameTraceModeUi {
  if (raw === 1) {
    return FrameTraceModeUi.NORMAL;
  }
  if (raw === 2) {
    return FrameTraceModeUi.DIAGNOSTIC;
  }
  return FrameTraceModeUi.OFF;
}

export interface FrameTraceApplyResult {
  status: number;
  applied: boolean;
}

export interface FrameTraceCountersUi {
  txSentBatches: number;
  txSentFrames: number;
  txDroppedCaptureOverwrite: number;
  txDroppedCapacity: number;
  txBudgetDropped: number;
  rxTrailersSeen: number;
  rxMatched: number;
  rxMissingTrailer: number;
  rxMissingTx: number;
  rxExpired: number;
  recorderDropped: number;
}

export function createEmptyFrameTraceCounters(): FrameTraceCountersUi {
  return {
    txSentBatches: 0,
    txSentFrames: 0,
    txDroppedCaptureOverwrite: 0,
    txDroppedCapacity: 0,
    txBudgetDropped: 0,
    rxTrailersSeen: 0,
    rxMatched: 0,
    rxMissingTrailer: 0,
    rxMissingTx: 0,
    rxExpired: 0,
    recorderDropped: 0
  };
}

export interface FrameTracePeerUi {
  participantSid: string;
  capKnown: boolean;
  ft: boolean;
  rx: boolean;
  clk: boolean;
  pres: boolean;
  clockState: string;
  clockUncertaintyUs: number;
  acceptedClockSamples: number;
}

export interface FrameTracePresentationCountsUi {
  pending: number;
  confirmed: number;
  superseded: number;
  disjoint: number;
  occluded: number;
  timeout: number;
  unsupported: number;
  reset: number;
}

export function createEmptyFrameTracePresentationCounts(): FrameTracePresentationCountsUi {
  return {
    pending: 0,
    confirmed: 0,
    superseded: 0,
    disjoint: 0,
    occluded: 0,
    timeout: 0,
    unsupported: 0,
    reset: 0
  };
}

export interface FrameTraceStageUi {
  key: string;
  kind: string;
  n: number;
  p50Us: number | null;
  p95Us: number | null;
  p99Us: number | null;
}

export interface FrameTraceLatestFrameUi {
  frameId: number;
  clockState: string;
  clockUncertaintyUs: number;
  e2eUncertaintyUs: number;
  networkUncertaintyUs: number;
  presentationStatus: string;
  presentationSource: string;
  presentId: number;
  rxPkts: number;
  txPkts: number;
  e2eCaptureToSubmitUs: number | null;
  e2eCaptureToDisplayUs: number | null;
  submitToDisplayUs: number | null;
  networkOneWayUs: number | null;
}

export interface FrameTraceTrackUi {
  trackSid: string;
  participantSid: string;
  tracked: boolean;
  trailerStripped: boolean;
  rxTrailersMatched: number;
  completedCount: number;
  presentationCounts: FrameTracePresentationCountsUi;
  stages: Array<FrameTraceStageUi>;
  latestFrame: FrameTraceLatestFrameUi | null;
}

export interface FrameTraceSnapshotUi {
  version: number;
  mode: FrameTraceModeUi;
  diagnosticRemainingMs: number;
  trailerGate: string;
  counters: FrameTraceCountersUi;
  peers: Array<FrameTracePeerUi>;
  tracks: Array<FrameTraceTrackUi>;
  unavailableStages: Array<string>;
  hasData: boolean;
}
