// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { netQuality } from '@kit.NetworkBoostKit';
import { CohavoraLogger, KernelNativeBridge, NativeQosStats } from 'core_kernel';
import {
  PipelineLatencySample,
  PipelineStageMetric,
  QosMetricsSnapshot,
  QosTier,
  createEmptyQosSnapshot
} from 'core_model';

const LOG_TAG: string = 'QosStatsTracker';

const QOS_HISTORY_CAP: number = 30;
const QOS_HISTORY_WINDOW_MS: number = 60000;
const QOS_SAMPLE_LIFETIME_MS: number = 6000;
const QOE_REPORT_THROTTLE_MS: number = 10000;

interface RawPipelineStageJson {
  value?: number | null;
  availability?: string;
  reason?: string;
  sampleCount?: number | null;
  resolutionUs?: number | null;
}

interface RawPipelineMetricsJson {
  captureMs?: RawPipelineStageJson;
  encodeMs?: RawPipelineStageJson;
  sendQueueMs?: RawPipelineStageJson;
  linkRttMs?: RawPipelineStageJson;
  networkRttEstimateMs?: RawPipelineStageJson;
  assemblyMs?: RawPipelineStageJson;
  jitterBufferMs?: RawPipelineStageJson;
  decodeMs?: RawPipelineStageJson;
  renderMs?: RawPipelineStageJson;
  renderDrawMs?: RawPipelineStageJson;
  audioPlayoutMs?: RawPipelineStageJson;
}

interface RawPipelineRowJson {
  version?: number;
  kind?: string;
  trackIndex?: number;
  trackSid?: string;
  local?: boolean;
  captureOverwrittenTotal?: number;
  remoteAgeMs?: number | null;
  metrics?: RawPipelineMetricsJson;
}

interface ParsedPipelineResult {
  rows: Array<PipelineLatencySample>;
  audioPlayoutMs: number;
  audioPlayoutStage?: PipelineStageMetric;
}

export class QosStatsTracker {
  private readonly clockMs: () => number;
  private latest: QosMetricsSnapshot = createEmptyQosSnapshot();
  private readonly history: Array<QosMetricsSnapshot> = [];
  private lastQoeReportAtMs: number = 0;

  constructor(clockMs: () => number = (): number => Date.now()) {
    this.clockMs = clockMs;
  }

  public async sampleRoom(roomHandle: number, isCurrent: () => boolean): Promise<QosMetricsSnapshot | null> {
    if (roomHandle <= 0) {
      return null;
    }
    const requestedAt: number = this.clockMs();
    const raw: NativeQosStats | null = await KernelNativeBridge.roomGetQosStats(roomHandle,
      (): boolean => isCurrent() && this.isRecent(requestedAt, QOS_SAMPLE_LIFETIME_MS));
    if (raw === null || !isCurrent() || !this.isRecent(requestedAt, QOS_SAMPLE_LIFETIME_MS)) {
      return null;
    }
    const parsedPipeline: ParsedPipelineResult = this.parsePipelineLatency(raw);
    const rttMs: number = Number.isFinite(raw.rttMs) && raw.rttMs >= 0 ? raw.rttMs : -1;
    const jitterMs: number = Number.isFinite(raw.jitterMs) && raw.jitterMs >= 0 ? raw.jitterMs : -1;
    const rawAvailBps: number = raw.availableSendBitrateKbps;
    const availSendKbps: number = Number.isFinite(rawAvailBps) && rawAvailBps >= 0 ? rawAvailBps : -1;

    let outboundBitrateKbps: number = -1;
    let inboundBitrateKbps: number = -1;
    let packetLossPct: number = -1;
    let audioJbMs: number = -1;
    let audioConcealmentPct: number = -1;
    const windowReady: boolean = raw.windowReady === true;
    const statsCachedReport: boolean = raw.statsCachedReport === true;

    if (windowReady) {
      const v2Up: number = raw.uplinkKbps ?? -1;
      const v2Down: number = raw.downlinkKbps ?? -1;
      const v2Loss: number = raw.windowPacketLossPercent ?? -1;
      const v2Jb: number = raw.windowAudioJitterBufferDelayMs ?? -1;
      const v2Conceal: number = raw.windowAudioConcealmentPercent ?? -1;
      outboundBitrateKbps = Number.isFinite(v2Up) && v2Up >= 0 ? Math.round(v2Up) : -1;
      inboundBitrateKbps = Number.isFinite(v2Down) && v2Down >= 0 ? Math.round(v2Down) : -1;
      packetLossPct = Number.isFinite(v2Loss) && v2Loss >= 0 ? Math.min(100, Math.max(0, v2Loss)) : -1;
        audioJbMs = Number.isFinite(v2Jb) && v2Jb >= 0 ? v2Jb : -1;
      audioConcealmentPct = Number.isFinite(v2Conceal) && v2Conceal >= 0 ? Math.min(100, Math.max(0, v2Conceal)) : -1;
    }

    const filteredPipeline: Array<PipelineLatencySample> = parsedPipeline.rows.filter(
      (row: PipelineLatencySample): boolean => (row.trackIndex ?? 0) > 0
    );
    const snap: QosMetricsSnapshot = {
      timestampMs: requestedAt,
      pipelineLatencyV2: filteredPipeline,
      audioPlayoutMs: parsedPipeline.audioPlayoutMs,
      audioPlayoutStage: parsedPipeline.audioPlayoutStage,
      windowReady: windowReady,
      statsCachedReport: statsCachedReport,
      rttMs: rttMs,
      jitterMs: jitterMs,
      packetLossPct: packetLossPct,
      outboundBitrateKbps: outboundBitrateKbps,
      inboundBitrateKbps: inboundBitrateKbps,
      availableSendBitrateKbps: availSendKbps,
      encodeFps: raw.encodeFps,
      decodeFps: raw.decodeFps,
      frameWidth: raw.frameWidth,
      frameHeight: raw.frameHeight,
      tier: windowReady ? this.classifyTier(raw.qualityTier) : QosTier.UNKNOWN,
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
      audioJitterBufferDelayMs: audioJbMs,
      audioConcealedSamples: raw.audioConcealedSamples ?? 0,
      audioTotalSamples: raw.audioTotalSamples ?? 0,
      audioConcealmentPct: audioConcealmentPct,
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

  private safeTrackRef(sid: string): string {
    if (sid.length === 0) {
      return '';
    }
    if (CohavoraLogger !== undefined && typeof CohavoraLogger.ref === 'function') {
      return CohavoraLogger.ref(sid);
    }
    return '';
  }

  private toStageMetric(raw: RawPipelineStageJson | undefined): PipelineStageMetric | undefined {
    if (raw === undefined) {
      return undefined;
    }
    const availability: string = raw.availability ?? 'unknown';
    const reason: string = raw.reason ?? 'not_reported';
    const valNum: number = (raw.value !== undefined && raw.value !== null && Number.isFinite(raw.value) && raw.value >= 0)
      ? raw.value : -1;
    const ms: number = availability === 'valid' ? valNum : -1;
    const metric: PipelineStageMetric = {
      ms: ms,
      availability: availability,
      reason: reason
    };
    if (raw.sampleCount !== undefined && raw.sampleCount !== null) {
      metric.sampleCount = raw.sampleCount;
    }
    if (raw.resolutionUs !== undefined && raw.resolutionUs !== null) {
      metric.resolutionUs = raw.resolutionUs;
    }
    return metric;
  }

  private putStage(
    stages: Record<string, PipelineStageMetric>,
    key: string,
    raw: RawPipelineStageJson | undefined
  ): void {
    const metric: PipelineStageMetric | undefined = this.toStageMetric(raw);
    if (metric !== undefined) {
      stages[key] = metric;
    }
  }

  private parseStagesRecord(metrics: RawPipelineMetricsJson | undefined): Record<string, PipelineStageMetric> {
    const stages: Record<string, PipelineStageMetric> = {};
    if (metrics === undefined) {
      return stages;
    }
    this.putStage(stages, 'captureMs', metrics.captureMs);
    this.putStage(stages, 'encodeMs', metrics.encodeMs);
    this.putStage(stages, 'sendQueueMs', metrics.sendQueueMs);
    this.putStage(stages, 'linkRttMs', metrics.linkRttMs);
    this.putStage(stages, 'networkRttEstimateMs', metrics.networkRttEstimateMs);
    this.putStage(stages, 'assemblyMs', metrics.assemblyMs);
    this.putStage(stages, 'jitterBufferMs', metrics.jitterBufferMs);
    this.putStage(stages, 'decodeMs', metrics.decodeMs);
    this.putStage(stages, 'renderMs', metrics.renderMs);
    this.putStage(stages, 'renderDrawMs', metrics.renderDrawMs);
    this.putStage(stages, 'audioPlayoutMs', metrics.audioPlayoutMs);
    return stages;
  }

  private parsePipelineLatency(raw: NativeQosStats): ParsedPipelineResult {
    const v2Json: string | undefined = raw.pipelineLatencyV2Json;
    if (v2Json !== undefined && v2Json.length > 0) {
      try {
        const parsed = JSON.parse(v2Json) as Array<RawPipelineRowJson>;
        if (Array.isArray(parsed)) {
          const rows: Array<PipelineLatencySample> = [];
          let roomAudioMs: number = -1;
          let roomAudioStage: PipelineStageMetric | undefined = undefined;
          const cap: number = Math.min(parsed.length, 32);
          for (let i: number = 0; i < cap; i++) {
            const row: RawPipelineRowJson = parsed[i];
            if (!row || !row.metrics || (row.version !== undefined && row.version !== 1)) continue;
            const stages: Record<string, PipelineStageMetric> = this.parseStagesRecord(row.metrics);
            const rowAudioStage: PipelineStageMetric | undefined = stages['audioPlayoutMs'];
            const rowAudioMs: number = rowAudioStage !== undefined && rowAudioStage.ms >= 0
              ? rowAudioStage.ms
              : -1;
            if (roomAudioStage === undefined && rowAudioStage !== undefined) {
              roomAudioStage = rowAudioStage;
            }
            if (roomAudioMs < 0 && rowAudioMs >= 0) {
              roomAudioMs = rowAudioMs;
            }
            if (row.kind === 'room_audio') {
              continue;
            }
            const trackIndex: number = row.trackIndex ?? 0;
            if (!Number.isFinite(trackIndex) || trackIndex <= 0) {
              continue;
            }
            const sid: string = row.trackSid ?? '';
            const sample: PipelineLatencySample = {
              trackSid: sid,
              trackIndex: trackIndex,
              trackRef: this.safeTrackRef(sid),
              local: row.local === true,
              captureMs: stages['captureMs']?.ms ?? -1,
              encodeMs: stages['encodeMs']?.ms ?? -1,
              sendQueueMs: stages['sendQueueMs']?.ms ?? -1,
              linkRttMs: stages['linkRttMs']?.ms ?? -1,
              networkRttEstimateMs: stages['networkRttEstimateMs']?.ms ?? -1,
              assemblyMs: stages['assemblyMs']?.ms ?? -1,
              jitterBufferMs: stages['jitterBufferMs']?.ms ?? -1,
              decodeMs: stages['decodeMs']?.ms ?? -1,
              renderMs: stages['renderMs']?.ms ?? -1,
              renderDrawMs: stages['renderDrawMs']?.ms ?? -1,
              audioPlayoutMs: rowAudioMs,
              captureOverwrittenTotal: row.captureOverwrittenTotal ?? 0,
              remoteAgeMs: (row.remoteAgeMs !== undefined && row.remoteAgeMs !== null) ? row.remoteAgeMs : undefined,
              stages: stages
            };
            rows.push(sample);
          }
          return {
            rows: rows,
            audioPlayoutMs: roomAudioMs,
            audioPlayoutStage: roomAudioStage
          };
        }
      } catch (_err) {
      }
    }

    return { rows: [], audioPlayoutMs: -1 };
  }

  private reportNetworkBoostQoe(snap: QosMetricsSnapshot): void {
    if (snap.timestampMs <= 0 || snap.tier === QosTier.UNKNOWN) {
      return;
    }
    const now: number = this.clockMs();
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
      if (CohavoraLogger !== undefined && typeof CohavoraLogger.debug === 'function') {
        CohavoraLogger.debug(LOG_TAG, 'reportNetworkBoostQoe', CohavoraLogger.formatSafeError(err as Object));
      }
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
    return this.latest;
  }

  public getHistory(): Array<QosMetricsSnapshot> {
    return this.history.filter((sample: QosMetricsSnapshot): boolean =>
      this.isRecent(sample.timestampMs, QOS_HISTORY_WINDOW_MS));
  }

  private isRecent(timestampMs: number, limitMs: number): boolean {
    const age: number = this.clockMs() - timestampMs;
    return timestampMs > 0 && age >= 0 && age <= limitMs;
  }

  public reset(): void {
    this.latest = createEmptyQosSnapshot();
    this.history.length = 0;
    this.lastQoeReportAtMs = 0;
  }

  private classifyTier(nativeTier: number): QosTier {
    if (nativeTier === -1 || nativeTier === 255) {
      return QosTier.UNKNOWN;
    }
    if (nativeTier >= QosTier.EXCELLENT && nativeTier <= QosTier.CRITICAL) {
      return nativeTier as QosTier;
    }
    return QosTier.UNKNOWN;
  }
}

export function formatAudioConcealmentSummary(concealedSamples: number, totalSamples: number): string {
  const concealed: number =
    Number.isFinite(concealedSamples) && concealedSamples > 0 ? Math.trunc(concealedSamples) : 0;
  const total: number =
    Number.isFinite(totalSamples) && totalSamples > 0 ? Math.trunc(totalSamples) : 0;
  if (total <= 0) {
    return `${concealed} / 0`;
  }
  const pct: number = Math.min(100, Math.max(0, (concealed * 100) / total));
  return `${concealed} / ${total} (${pct.toFixed(2)}%)`;
}
