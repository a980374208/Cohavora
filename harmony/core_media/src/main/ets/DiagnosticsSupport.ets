// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, KernelCapabilitySummary, KernelInfoProvider, NativeDeviceCheckResult } from 'core_kernel';
import { AppStrings, QosMetricsSnapshot } from 'core_model';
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

  public static buildRedactedReport(
    serverUrl: string,
    meetingId: string,
    qos: QosMetricsSnapshot,
    crashRecords: Array<CrashEvidenceRecord> = []
  ): string {
    const summary: KernelCapabilitySummary = KernelInfoProvider.getCapabilitiesSummary();
    const lines: Array<string> = [
      `Cohavora OHOS Diagnostics`,
      `Kernel ABI: v${summary.abiVersion} (${summary.abiTag})`,
      `Business ABI: v${summary.businessAbiVersion} (${summary.businessAbiTag})`,
      `Codec: ${summary.activeVideoCodec} (AVCodec=${summary.avcodecOhosAvailable})`,
      `Encoder Caps: ${summary.videoEncoderSummary}`,
      `Decoder Caps: ${summary.videoDecoderSummary}`,
      `E2EE: supported=${summary.supportsE2ee}, backend=${summary.e2eeBackendAvailable}`,
      `Server: ${SafeLogRedactor.redactUrl(serverUrl)}`,
      `Meeting: ${meetingId}`,
      `QoS: rtt=${qos.rttMs}ms jitter=${qos.jitterMs}ms loss=${qos.packetLossPct}% out=${qos.outboundBitrateKbps}kbps in=${qos.inboundBitrateKbps}kbps ${qos.frameWidth}x${qos.frameHeight}@${qos.encodeFps}fps`
    ];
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
