// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, CohavoraLogger, KernelCapabilitySummary, KernelInfoProvider, NativeDeviceCheckResult } from 'core_kernel';
import { AppStrings, PipelineLatencySample, PipelineStageMetric, QosMetricsSnapshot, QosTier } from 'core_model';
import { SafeLogRedactor } from 'core_network';
import { CrashEvidenceRecord } from './CrashEvidenceStore';

export interface MediaOperationCapabilities {
  canCaptureAudio: boolean;
  canCaptureCamera: boolean;
  canCaptureScreen: boolean;
  canRecordLocally: boolean;
  canUseE2ee: boolean;
  canUseHardwareVideoEncode: boolean;
}

export interface DeviceCheckReport {
  passed: boolean;
  micReady: boolean;
  cameraReady: boolean;
  speakerReady: boolean;
  networkReady: boolean;
  summary: string;
}

export class PrejoinDeviceChecks {
  public static runCheck(
    micAvailable: boolean,
    cameraAvailable: boolean,
    speakerAvailable: boolean,
    networkReachable: boolean
  ): DeviceCheckReport {
    const res: NativeDeviceCheckResult = BusinessNativeBridge.prejoinRunDeviceCheck(
      micAvailable,
      cameraAvailable,
      speakerAvailable,
      networkReachable
    );
    return {
      passed: res.passed,
      micReady: res.micReady,
      cameraReady: res.cameraReady,
      speakerReady: res.speakerReady,
      networkReady: res.networkReady,
      summary: res.summary.length > 0
        ? res.summary
        : AppStrings.get(res.passed ? 'media_device_check_ok' : 'media_device_check_warn')
    };
  }
}

export class DiagnosticsSupport {
  public static resolveCapabilities(): MediaOperationCapabilities {
    const summary: KernelCapabilitySummary = KernelInfoProvider.getCapabilitiesSummary();
    return {
      canCaptureAudio: summary.supportsAudio,
      canCaptureCamera: summary.supportsVideo,
      canCaptureScreen: summary.supportsScreenShare,
      canRecordLocally: true,
      canUseE2ee: summary.supportsE2ee && summary.e2eeBackendAvailable,
      canUseHardwareVideoEncode: summary.avcodecOhosAvailable
    };
  }

  private static formatMetricValue(val: number | undefined, suffix: string): string {
    if (val === undefined || !Number.isFinite(val) || val < 0) {
      return '-';
    }
    return `${val}${suffix}`;
  }

  private static safeRef(value: string): string {
    if (value.length === 0) {
      return 'none';
    }
    if (CohavoraLogger !== undefined && typeof CohavoraLogger.ref === 'function') {
      return CohavoraLogger.ref(value);
    }
    return '<redacted>';
  }

  public static buildRedactedQosObject(qos: QosMetricsSnapshot): Record<string, Object> {
    const out: Record<string, Object> = {};
    const available: boolean = qos.timestampMs > 0;
    out['available'] = available;
    out['windowReady'] = qos.windowReady === true;
    out['statsCachedReport'] = qos.statsCachedReport === true;
    out['qualityTier'] = qos.tier;
    if (!available) {
      return out;
    }
    const putNonNeg = (key: string, val: number | undefined): void => {
      if (val !== undefined && Number.isFinite(val) && val >= 0) {
        out[key] = val;
      }
    };
    putNonNeg('rttMs', qos.rttMs);
    putNonNeg('jitterMs', qos.jitterMs);
    putNonNeg('packetLossPct', qos.packetLossPct);
    putNonNeg('outboundBitrateKbps', qos.outboundBitrateKbps);
    putNonNeg('inboundBitrateKbps', qos.inboundBitrateKbps);
    putNonNeg('availableSendBitrateKbps', qos.availableSendBitrateKbps);
    putNonNeg('encodeFps', qos.encodeFps);
    putNonNeg('decodeFps', qos.decodeFps);
    out['frameWidth'] = qos.frameWidth;
    out['frameHeight'] = qos.frameHeight;
    out['videoSendWidth'] = qos.videoSendWidth ?? 0;
    out['videoSendHeight'] = qos.videoSendHeight ?? 0;
    out['videoRecvWidth'] = qos.videoRecvWidth ?? 0;
    out['videoRecvHeight'] = qos.videoRecvHeight ?? 0;
    out['videoFreezeCount'] = qos.videoFreezeCount ?? 0;
    out['videoFramesDropped'] = qos.videoFramesDropped ?? 0;
    putNonNeg('audioJitterBufferDelayMs', qos.audioJitterBufferDelayMs);
    putNonNeg('audioConcealmentPct', qos.audioConcealmentPct);
    out['audioConcealedSamples'] = qos.audioConcealedSamples ?? 0;
    out['audioTotalSamples'] = qos.audioTotalSamples ?? 0;
    putNonNeg('audioPlayoutMs', qos.audioPlayoutMs);
    if (qos.audioPlayoutStage !== undefined) {
      const st: PipelineStageMetric = qos.audioPlayoutStage;
      const stObj: Record<string, Object> = {};
      if (Number.isFinite(st.ms) && st.ms >= 0) stObj['value'] = st.ms;
      stObj['availability'] = SafeLogRedactor.redactText(st.availability);
      stObj['reason'] = SafeLogRedactor.redactText(st.reason);
      if (st.sampleCount !== undefined) stObj['sampleCount'] = st.sampleCount;
      out['audioPlayoutStage'] = stObj;
    }
    out['powerEfficientEncoder'] = qos.powerEfficientEncoder === true;
    out['powerEfficientDecoder'] = qos.powerEfficientDecoder === true;
    out['videoEncoderImpl'] = SafeLogRedactor.redactText(qos.videoEncoderImpl ?? '');
    out['videoDecoderImpl'] = SafeLogRedactor.redactText(qos.videoDecoderImpl ?? '');
    out['videoSendCodec'] = SafeLogRedactor.redactText(qos.videoSendCodec ?? '');
    out['videoRecvCodec'] = SafeLogRedactor.redactText(qos.videoRecvCodec ?? '');
    out['audioCodec'] = SafeLogRedactor.redactText(qos.audioCodec ?? '');
    out['qualityLimitationReason'] = SafeLogRedactor.redactText(qos.qualityLimitationReason ?? '');
    out['transportProtocol'] = SafeLogRedactor.redactText(qos.transportProtocol ?? '');
    out['peerConnectionCount'] = qos.peerConnectionCount ?? 0;
    out['successfulPeerConnectionCount'] = qos.successfulPeerConnectionCount ?? 0;

    const rowsOut: Array<Record<string, Object>> = [];
    const pipeline: Array<PipelineLatencySample> = qos.pipelineLatency ?? [];
    for (let i: number = 0; i < pipeline.length; i++) {
      const row: PipelineLatencySample = pipeline[i];
      const rec: Record<string, Object> = {};
      if ((row.trackIndex ?? 0) > 0) {
        rec['trackIndex'] = row.trackIndex ?? 0;
      } else if (row.trackRef !== undefined && row.trackRef.length > 0) {
        rec['trackRef'] = row.trackRef;
      } else if (row.trackSid.length > 0) {
        rec['trackRef'] = DiagnosticsSupport.safeRef(row.trackSid);
      }
      rec['local'] = row.local;
      if (row.local && row.captureOverwrittenTotal !== undefined) {
        rec['captureOverwrittenTotal'] = row.captureOverwrittenTotal;
      }
      if (!row.local && row.remoteAgeMs !== undefined) {
        rec['remoteAgeMs'] = row.remoteAgeMs;
      }
      if (row.stages !== undefined) {
        const metricsObj: Record<string, Object> = {};
        const keys: Array<string> = Object.keys(row.stages);
        for (let k: number = 0; k < keys.length; k++) {
          const key: string = keys[k];
          const sm: PipelineStageMetric = row.stages[key];
          const smObj: Record<string, Object> = {};
          if (Number.isFinite(sm.ms) && sm.ms >= 0) smObj['value'] = sm.ms;
          smObj['availability'] = SafeLogRedactor.redactText(sm.availability);
          smObj['reason'] = SafeLogRedactor.redactText(sm.reason);
          if (sm.sampleCount !== undefined) smObj['sampleCount'] = sm.sampleCount;
          if (sm.resolutionUs !== undefined) smObj['resolutionUs'] = sm.resolutionUs;
          metricsObj[key] = smObj;
        }
        rec['metrics'] = metricsObj;
      } else {
        const putLegacy = (key: string, val: number): void => {
          if (Number.isFinite(val) && val >= 0) rec[key] = val;
        };
        putLegacy('captureMs', row.captureMs);
        putLegacy('encodeMs', row.encodeMs);
        putLegacy('sendQueueMs', row.sendQueueMs);
        putLegacy('linkRttMs', row.linkRttMs);
        putLegacy('networkRttEstimateMs', row.networkRttEstimateMs);
        putLegacy('assemblyMs', row.assemblyMs);
        putLegacy('jitterBufferMs', row.jitterBufferMs);
        putLegacy('decodeMs', row.decodeMs);
        putLegacy('renderMs', row.renderMs);
        putLegacy('renderDrawMs', row.renderDrawMs);
      }
      rowsOut.push(rec);
    }
    out['pipelineLatency'] = rowsOut;
    return out;
  }

  public static buildRedactedReport(
    serverUrl: string,
    meetingId: string,
    qos: QosMetricsSnapshot,
    crashRecords: Array<CrashEvidenceRecord> = [],
    frameTraceSummary: string = ''
  ): string {
    const summary: KernelCapabilitySummary = KernelInfoProvider.getCapabilitiesSummary();
    const qosLine: string = qos.timestampMs > 0
      ? `QoS: tier=${QosTier[qos.tier] ?? 'UNKNOWN'} rtt=${DiagnosticsSupport.formatMetricValue(qos.rttMs, 'ms')} ` +
        `jitter=${DiagnosticsSupport.formatMetricValue(qos.jitterMs, 'ms')} ` +
        `loss=${DiagnosticsSupport.formatMetricValue(qos.packetLossPct, '%')} ` +
        `out=${DiagnosticsSupport.formatMetricValue(qos.outboundBitrateKbps, 'kbps')} ` +
        `in=${DiagnosticsSupport.formatMetricValue(qos.inboundBitrateKbps, 'kbps')} ` +
        `${qos.frameWidth}x${qos.frameHeight}@${qos.encodeFps}fps`
      : 'QoS: unavailable';
    const lines: Array<string> = [
      `Cohavora OHOS Diagnostics`,
      `Kernel ABI: v${summary.abiVersion} (${summary.abiTag})`,
      `Business ABI: v${summary.businessAbiVersion} (${summary.businessAbiTag})`,
      `Codec: ${summary.activeVideoCodec} (AVCodec=${summary.avcodecOhosAvailable})`,
      `Encoder Caps: ${summary.videoEncoderSummary}`,
      `Decoder Caps: ${summary.videoDecoderSummary}`,
      `E2EE: supported=${summary.supportsE2ee}, backend=${summary.e2eeBackendAvailable}`,
      `Server: ${SafeLogRedactor.redactUrl(serverUrl)}`,
      `MeetingRef: ${DiagnosticsSupport.safeRef(meetingId)}`,
      qosLine
    ];
    if (frameTraceSummary.trim().length > 0) {
      lines.push(`FrameTrace: ${SafeLogRedactor.redactText(frameTraceSummary.trim())}`);
    }
    if (crashRecords.length > 0) {
      lines.push(`Recent Crash/Fault Evidence (${crashRecords.length}):`);
      const maxOut: number = Math.min(8, crashRecords.length);
      for (let i: number = 0; i < maxOut; i++) {
        const r: CrashEvidenceRecord = crashRecords[i];
        lines.push(`- [${r.recordedAtMs}] (${r.category}) ${SafeLogRedactor.redactText(r.summary)}`);
      }
    }
    return lines.join('\n');
  }
}
