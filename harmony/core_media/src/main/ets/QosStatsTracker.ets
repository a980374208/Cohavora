// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { netQuality } from '@kit.NetworkBoostKit';
import { KernelNativeBridge, NativeQosStats } from 'core_kernel';
import { QosMetricsSnapshot, QosTier, createEmptyQosSnapshot } from 'core_model';

const QOS_HISTORY_CAP: number = 30;
const QOE_REPORT_THROTTLE_MS: number = 10000;

export class QosStatsTracker {
  private latest: QosMetricsSnapshot = createEmptyQosSnapshot();
  private readonly history: Array<QosMetricsSnapshot> = [];
  private lastQoeReportAtMs: number = 0;

  public async sampleRoom(roomHandle: number): Promise<QosMetricsSnapshot> {
    if (roomHandle <= 0) {
      return this.latest;
    }
    const raw: NativeQosStats = await KernelNativeBridge.roomGetQosStats(roomHandle);
    const snap: QosMetricsSnapshot = {
      timestampMs: Date.now(),
      rttMs: raw.rttMs,
      jitterMs: raw.jitterMs,
      packetLossPct: raw.packetLossPct,
      outboundBitrateKbps: raw.outboundBitrateKbps,
      inboundBitrateKbps: raw.inboundBitrateKbps,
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
    this.history.push(snap);
    if (this.history.length > QOS_HISTORY_CAP) {
      this.history.shift();
    }
    this.reportNetworkBoostQoe(snap);
    return snap;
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
    } catch (_) {
    }
  }

  public getLatest(): QosMetricsSnapshot {
    return this.latest;
  }

  public getHistory(): Array<QosMetricsSnapshot> {
    return this.history.slice(0);
  }

  public reset(): void {
    this.latest = createEmptyQosSnapshot();
    this.history.length = 0;
    this.lastQoeReportAtMs = 0;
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
