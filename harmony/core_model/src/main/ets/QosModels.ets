// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum QosTier {
  EXCELLENT = 0,
  GOOD = 1,
  FAIR = 2,
  POOR = 3,
  CRITICAL = 4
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
}

export interface QosMetricsSnapshot {
  pipelineLatency?: Array<PipelineLatencySample>;
  audioPlayoutMs?: number;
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
    rttMs: 0,
    jitterMs: 0,
    packetLossPct: 0,
    outboundBitrateKbps: 0,
    inboundBitrateKbps: 0,
    availableSendBitrateKbps: 0,
    encodeFps: 0,
    decodeFps: 0,
    frameWidth: 0,
    frameHeight: 0,
    tier: QosTier.GOOD,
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
    audioJitterBufferDelayMs: 0,
    audioConcealedSamples: 0,
    audioTotalSamples: 0,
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
