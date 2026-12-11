// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { netQuality } from '@kit.NetworkBoostKit';
import { CohavoraLogger, KernelNativeBridge, NativeQosStats } from 'core_kernel';
import { PipelineLatencySample, QosMetricsSnapshot, QosTier, createEmptyQosSnapshot } from 'core_model';

const LOG_TAG: string = 'QosStatsTracker';

const QOS_HISTORY_CAP: number = 30;
const QOS_HISTORY_WINDOW_MS: number = 60000;
const QOS_SAMPLE_LIFETIME_MS: number = 6000;
const QOE_REPORT_THROTTLE_MS: number = 10000;

export class QosStatsTracker {
  private latest: QosMetricsSnapshot = createEmptyQosSnapshot();
  private readonly history: Array<QosMetricsSnapshot> = [];
  private lastQoeReportAtMs: number = 0;
  private bitrateSampleAtMs: number = 0;
  private bytesSent: number = 0;
  private bytesReceived: number = 0;

  public async sampleRoom(roomHandle: number, isCurrent: () => boolean): Promise<QosMetricsSnapshot | null> {
    if (roomHandle <= 0) {
      return null;
    }
    const requestedAt: number = Date.now();
    const raw: NativeQosStats | null = await KernelNativeBridge.roomGetQosStats(roomHandle,
      (): boolean => isCurrent() && this.isRecent(requestedAt, QOS_SAMPLE_LIFETIME_MS));
    if (raw === null || !isCurrent() || !this.isRecent(requestedAt, QOS_SAMPLE_LIFETIME_MS)) {
      return null;
    }
    const pipeline: Array<PipelineLatencySample> = this.parsePipelineLatency(raw.pipelineLatencyJson);
    const sampleAt: number = raw.timestampMs > 0 ? raw.timestampMs : requestedAt;
    const interval: number = sampleAt - this.bitrateSampleAtMs;
    const rateReady: boolean =
      this.bitrateSampleAtMs > 0 && interval > 0 && interval <= QOS_SAMPLE_LIFETIME_MS;
    const outboundBitrateKbps: number = rateReady && raw.totalBytesSent >= this.bytesSent
      ? Math.round((raw.totalBytesSent - this.bytesSent) * 8 / interval) : -1;
    const inboundBitrateKbps: number = rateReady && raw.totalBytesReceived >= this.bytesReceived
      ? Math.round((raw.totalBytesReceived - this.bytesReceived) * 8 / interval) : -1;
    this.bitrateSampleAtMs = sampleAt;
    this.bytesSent = raw.totalBytesSent;
    this.bytesReceived = raw.totalBytesReceived;
    const snap: QosMetricsSnapshot = {
      timestampMs: requestedAt,
      pipelineLatency: pipeline.filter((row: PipelineLatencySample): boolean => (row.trackSid?.length ?? 0) > 0),
      audioPlayoutMs: pipeline[0]?.audioPlayoutMs ?? -1,
      rttMs: raw.rttMs,
      jitterMs: raw.jitterMs,
      packetLossPct: raw.packetLossPct,
      outboundBitrateKbps: outboundBitrateKbps,
      inboundBitrateKbps: inboundBitrateKbps,
      availableSendBitrateKbps: raw.availableSendBitrateKbps,
      encodeFps: raw.encodeFps,
      decodeFps: raw.decodeFps,
      frameWidth: raw.frameWidth,
      frameHeight: raw.frameHeight,
      tier: this.classifyTier(raw.qualityTier, raw.rttMs, raw.packetLossPct),
      inboundPacketsReceived: raw.inboundPacketsReceived ?? 0,
      inboundPacketsLost: raw.inboundPacketsLost ?? 0,
      outboundPacketsSent: raw.outboundPacketsSent ?? 0,
      retransmittedPacketsSent: raw.retransmittedPacketsSent ?? 0,
      videoSendWidth: raw.videoSendWidth ?? 0,
      videoSendHeight: raw.videoSendHeight ?? 0,
      videoRecvWidth: raw.videoRecvWidth ?? 0,
      videoRecvHeight: raw.videoRecvHeight ?? 0,
      videoFreezeCount: raw.videoFreezeCount ?? 0,
      videoFramesDropped: raw.videoFramesDropped ?? 0,
      audioJitterBufferDelayMs: raw.audioJitterBufferDelayMs ?? 0,
      audioConcealedSamples: raw.audioConcealedSamples ?? 0,
      audioTotalSamples: raw.audioTotalSamples ?? 0,
      powerEfficientEncoder: raw.powerEfficientEncoder ?? false,
      powerEfficientDecoder: raw.powerEfficientDecoder ?? false,
      videoEncoderImpl: raw.videoEncoderImpl ?? '',
      videoDecoderImpl: raw.videoDecoderImpl ?? '',
      videoSendCodec: raw.videoSendCodec ?? '',
      videoRecvCodec: raw.videoRecvCodec ?? '',
      audioCodec: raw.audioCodec ?? '',
      qualityLimitationReason: raw.qualityLimitationReason ?? '',
      transportProtocol: raw.transportProtocol ?? '',
      peerConnectionCount: raw.peerConnectionCount ?? 0,
      successfulPeerConnectionCount: raw.successfulPeerConnectionCount ?? 0
    };
    this.latest = snap;
    const historySample: QosMetricsSnapshot = {
      timestampMs: snap.timestampMs, rttMs: snap.rttMs, jitterMs: snap.jitterMs,
      packetLossPct: snap.packetLossPct, outboundBitrateKbps: snap.outboundBitrateKbps,
      inboundBitrateKbps: snap.inboundBitrateKbps, availableSendBitrateKbps: snap.availableSendBitrateKbps,
      encodeFps: snap.encodeFps, decodeFps: snap.decodeFps, frameWidth: snap.frameWidth,
      frameHeight: snap.frameHeight, tier: snap.tier
    };
    this.history.push(historySample);
    while (this.history.length > QOS_HISTORY_CAP ||
      (this.history.length > 0 && snap.timestampMs - this.history[0].timestampMs > QOS_HISTORY_WINDOW_MS)) {
      this.history.shift();
    }
    this.reportNetworkBoostQoe(snap);
    return snap;
  }

  private parsePipelineLatency(json: string | undefined): Array<PipelineLatencySample> {
    if (json === undefined || json.length === 0) return [];
    try {
      return JSON.parse(json) as Array<PipelineLatencySample>;
    } catch (_err) {
      return [];
    }
  }

  private reportNetworkBoostQoe(snap: QosMetricsSnapshot): void {
    const now: number = Date.now();
    if (now - this.lastQoeReportAtMs < QOE_REPORT_THROTTLE_MS) {
      return;
    }
    this.lastQoeReportAtMs = now;
    let qoeType: netQuality.QoeType = 'good';
    if (snap.packetLossPct >= 5) {
      qoeType = 'packetLost';
    } else if (snap.jitterMs >= 40) {
      qoeType = 'highJitter';
    } else if (snap.rttMs >= 260 || snap.tier >= QosTier.POOR) {
      qoeType = 'highLatency';
    }
    try {
      netQuality.reportQoe({
        serviceType: 'videoConference',
        qoeType: qoeType
      });
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'reportNetworkBoostQoe', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  public getLatest(): QosMetricsSnapshot {
    return this.isRecent(this.latest.timestampMs, QOS_SAMPLE_LIFETIME_MS) ? this.latest : createEmptyQosSnapshot();
  }

  public expireLatest(): QosMetricsSnapshot | null {
    if (this.latest.timestampMs <= 0 || this.isRecent(this.latest.timestampMs, QOS_SAMPLE_LIFETIME_MS)) {
      return null;
    }
    this.latest = createEmptyQosSnapshot();
    this.bitrateSampleAtMs = 0;
    return this.latest;
  }

  public getHistory(): Array<QosMetricsSnapshot> {
    return this.history.filter((sample: QosMetricsSnapshot): boolean =>
      this.isRecent(sample.timestampMs, QOS_HISTORY_WINDOW_MS));
  }

  private isRecent(timestampMs: number, limitMs: number): boolean {
    const age: number = Date.now() - timestampMs;
    return timestampMs > 0 && age >= 0 && age <= limitMs;
  }

  public reset(): void {
    this.latest = createEmptyQosSnapshot();
    this.history.length = 0;
    this.lastQoeReportAtMs = 0;
    this.bitrateSampleAtMs = 0;
  }

  private classifyTier(nativeTier: number, rttMs: number, packetLossPct: number): QosTier {
    if (nativeTier >= QosTier.EXCELLENT && nativeTier <= QosTier.CRITICAL) {
      return nativeTier as QosTier;
    }
    if (packetLossPct >= 10 || rttMs >= 500) {
      return QosTier.CRITICAL;
    }
    if (packetLossPct >= 5 || rttMs >= 260) {
      return QosTier.POOR;
    }
    if (packetLossPct >= 2 || rttMs >= 140) {
      return QosTier.FAIR;
    }
    if (rttMs >= 60) {
      return QosTier.GOOD;
    }
    return QosTier.EXCELLENT;
  }
}
