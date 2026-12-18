// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  FrameTraceModeUi,
  FrameTracePeerUi,
  FrameTraceSnapshotUi,
  FrameTraceStageUi,
  FrameTraceTrackUi,
  PipelineLatencySample,
  PipelineStageMetric,
  QosMetricsSnapshot,
  QosTier,
  createEmptyQosSnapshot
} from 'core_model';
import { CohavoraLogger } from 'core_kernel';
import {
  CohavoraPrimaryButton,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { AudioRouteKind, FrameTraceSnapshotParser, formatAudioConcealmentSummary } from 'core_media';
import { MeetingStrings } from './MeetingStrings';

export enum QosDrawerTab {
  OVERVIEW = 'overview',
  VIDEO = 'video',
  AUDIO = 'audio',
  FRAME_TRACE = 'frame_trace',
  DIAGNOSTICS = 'diag'
}

export function qosTierColor(snap: QosMetricsSnapshot): string {
  if (snap.timestampMs <= 0) {
    return '#FF94A3B8';
  }
  switch (snap.tier) {
    case QosTier.EXCELLENT:
      return '#FF4ADE80';
    case QosTier.GOOD:
      return '#FF38BDF8';
    case QosTier.FAIR:
      return '#FFFBBF24';
    case QosTier.POOR:
    case QosTier.CRITICAL:
      return '#FFEF4444';
    default:
      return '#FF94A3B8';
  }
}

function formatLatencyMs(value: number): string {
  return Number.isFinite(value) && value >= 0 ? `${value.toFixed(1)} ms` : '—';
}

function formatCodecImplDisplay(codec: string, impl: string): string {
  const baseCodec: string = codec.length > 0 ? codec : 'auto';
  return impl.length > 0 ? `${baseCodec} · ${impl}` : baseCodec;
}

function stageMetric(row: PipelineLatencySample, key: string): PipelineStageMetric | undefined {
  return row.stages !== undefined ? row.stages[key] : undefined;
}

function pipelineStageText(stage: PipelineStageMetric | undefined, fallbackMs: number): string {
  if (stage !== undefined) {
    if (stage.reason === 'ok') {
      return formatLatencyMs(stage.ms);
    }
    if (stage.reason === 'remote_window_unknown') {
      return Number.isFinite(stage.ms) && stage.ms >= 0 ? `~${stage.ms.toFixed(1)} ms` : '—';
    }
    return MeetingStrings.pipelineReasonLabel(stage.reason);
  }
  return formatLatencyMs(fallbackMs);
}

function pipelineRowKey(row: PipelineLatencySample): string {
  if ((row.trackIndex ?? 0) > 0) {
    return `${row.local ? 'L' : 'R'}#${row.trackIndex ?? 0}`;
  }
  if (row.trackRef !== undefined && row.trackRef.length > 0) {
    return `${row.local ? 'L' : 'R'}:${row.trackRef}`;
  }
  return row.trackSid.length > 0 ? row.trackSid : (row.local ? 'L' : 'R');
}

function drawQosTrendCanvas(
  ctx: CanvasRenderingContext2D,
  width: number,
  height: number,
  history: Array<QosMetricsSnapshot>,
  rtt: boolean
): string {
  let validCount: number = 0;
  let peak: number = 0;
  for (let i: number = 0; i < history.length; i++) {
    const sample: QosMetricsSnapshot = history[i];
    if (rtt) {
      if (Number.isFinite(sample.rttMs) && sample.rttMs >= 0) {
        validCount++;
        peak = Math.max(peak, sample.rttMs);
      }
    } else {
      const upValid: boolean = Number.isFinite(sample.outboundBitrateKbps) && sample.outboundBitrateKbps >= 0;
      const downValid: boolean = Number.isFinite(sample.inboundBitrateKbps) && sample.inboundBitrateKbps >= 0;
      if (upValid) {
        validCount++;
        peak = Math.max(peak, sample.outboundBitrateKbps);
      }
      if (downValid) {
        validCount++;
        peak = Math.max(peak, sample.inboundBitrateKbps);
      }
    }
  }
  const peakText: string = validCount < 2
    ? ''
    : MeetingStrings.qosTrendPeak(Math.round(peak), rtt ? 'ms' : 'kbps');
  if (width <= 10 || height <= 10) {
    return peakText;
  }
  ctx.clearRect(0, 0, width, height);
  ctx.fillStyle = '#0E1520';
  ctx.fillRect(0, 0, width, height);
  ctx.fillStyle = '#E2E8F0';
  ctx.font = '11vp sans-serif';
  if (validCount < 2) {
    ctx.textAlign = 'center';
    ctx.fillText(MeetingStrings.qosWaitingForSamples(), width / 2, height / 2);
    return peakText;
  }
  ctx.lineWidth = 2;
  const topPad: number = 6;
  const bottomPad: number = 6;
  const plotHeight: number = Math.max(1, height - topPad - bottomPad);
  const seriesCount: number = rtt ? 1 : 2;
  for (let series: number = 0; series < seriesCount; series++) {
    const color: string = rtt ? '#F59E0B' : (series === 0 ? '#22C55E' : '#38BDF8');
    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.beginPath();
    let active: boolean = false;
    let runLen: number = 0;
    let lastX: number = 0;
    let lastY: number = 0;
    const singlesX: Array<number> = [];
    const singlesY: Array<number> = [];
    for (let index: number = 0; index < history.length; index++) {
      const sample: QosMetricsSnapshot = history[index];
      const value: number = rtt ? sample.rttMs : (series === 0 ? sample.outboundBitrateKbps : sample.inboundBitrateKbps);
      if (!Number.isFinite(value) || value < 0) {
        if (active && runLen === 1) {
          singlesX.push(lastX);
          singlesY.push(lastY);
        }
        active = false;
        runLen = 0;
        continue;
      }
      const x: number = history.length <= 1 ? width / 2 : 4 + index * (width - 8) / (history.length - 1);
      const y: number = height - bottomPad - plotHeight * value / Math.max(1, peak);
      if (!active) {
        ctx.moveTo(x, y);
        active = true;
        runLen = 1;
      } else {
        ctx.lineTo(x, y);
        runLen += 1;
      }
      lastX = x;
      lastY = y;
    }
    if (active && runLen === 1) {
      singlesX.push(lastX);
      singlesY.push(lastY);
    }
    ctx.stroke();
    for (let pIdx: number = 0; pIdx < singlesX.length; pIdx++) {
      ctx.beginPath();
      ctx.arc(singlesX[pIdx], singlesY[pIdx], 2.5, 0, Math.PI * 2);
      ctx.fill();
    }
  }
  return peakText;
}

@ComponentV2
struct QosKpiCardV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param label: string = '';
  @Param value: string = '';

  build() {
    Column({ space: 4 }) {
      Text(this.label)
        .fontSize(11)
        .fontColor(paletteForMode(this.themeMode).textSub)
      Text(this.value)
        .fontSize(11)
        .fontWeight(FontWeight.Bold)
        .fontColor(paletteForMode(this.themeMode).text)
        .textAlign(TextAlign.Center)
    }
    .layoutWeight(1)
    .padding({ top: 8, bottom: 8, left: 3, right: 3 })
    .borderRadius(10)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }
}

@ComponentV2
struct QosMetricRowV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param label: string = '';
  @Param val: string = '';

  build() {
    Row({ space: 8 }) {
      Text(this.label)
        .fontSize(12)
        .fontColor(paletteForMode(this.themeMode).textSub)
        .flexShrink(0)
        .constraintSize({ maxWidth: '52%' })
      Text(this.val)
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
        .layoutWeight(1)
        .textAlign(TextAlign.End)
    }
    .width('100%')
    .alignItems(VerticalAlign.Top)
    .padding({ top: 6, bottom: 6 })
  }
}

@ComponentV2
struct QosCodecRowV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param label: string = '';
  @Param codecImplText: string = '';
  @Param hardwareAccelerated: boolean = false;

  build() {
    Column({ space: 4 }) {
      Row({ space: 8 }) {
        Text(this.label)
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).textSub)
          .flexShrink(0)
        Blank()
        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: MeetingStrings.qosHardwareBadge(this.hardwareAccelerated),
          tone: this.hardwareAccelerated ? StatusBadgeTone.SUCCESS : StatusBadgeTone.ACCENT
        })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Text(this.codecImplText)
        .fontSize(12.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')
        .textAlign(TextAlign.End)
    }
    .width('100%')
    .padding({ top: 6, bottom: 6 })
  }
}

@ComponentV2
struct PipelineTrackCardV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param row: PipelineLatencySample = {
    trackSid: '',
    trackRef: '',
    trackIndex: 0,
    local: false,
    captureMs: -1,
    encodeMs: -1,
    sendQueueMs: -1,
    linkRttMs: -1,
    networkRttEstimateMs: -1,
    assemblyMs: -1,
    jitterBufferMs: -1,
    decodeMs: -1,
    renderMs: -1,
    renderDrawMs: -1,
    audioPlayoutMs: -1
  };

  build() {
    Column({ space: 2 }) {
      Text(MeetingStrings.pipelineTrackLabelByIndex(this.row.local, this.row.trackIndex ?? 0, this.row.trackRef ?? ''))
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(paletteForMode(this.themeMode).text)
      QosMetricRowV2({
        themeMode: this.themeMode,
        label: MeetingStrings.qosMetricLabel('Capture preprocessing'),
        val: pipelineStageText(stageMetric(this.row, 'captureMs'), this.row.captureMs)
      })
      QosMetricRowV2({
        themeMode: this.themeMode,
        label: MeetingStrings.qosMetricLabel('Encode'),
        val: pipelineStageText(stageMetric(this.row, 'encodeMs'), this.row.encodeMs)
      })
      QosMetricRowV2({
        themeMode: this.themeMode,
        label: MeetingStrings.qosMetricLabel('Send queue (ms/packet)'),
        val: pipelineStageText(stageMetric(this.row, 'sendQueueMs'), this.row.sendQueueMs)
      })
      if (this.row.local) {
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Publisher link RTT'),
          val: pipelineStageText(stageMetric(this.row, 'linkRttMs'), this.row.linkRttMs)
        })
      } else {
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Network (RTT estimate)'),
          val: pipelineStageText(stageMetric(this.row, 'networkRttEstimateMs'), this.row.networkRttEstimateMs)
        })
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Receive: assembly / jitter buffer'),
          val: `${pipelineStageText(stageMetric(this.row, 'assemblyMs'), this.row.assemblyMs)} / ${pipelineStageText(stageMetric(this.row, 'jitterBufferMs'), this.row.jitterBufferMs)}`
        })
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Decode'),
          val: pipelineStageText(stageMetric(this.row, 'decodeMs'), this.row.decodeMs)
        })
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Render: decode to submit'),
          val: pipelineStageText(stageMetric(this.row, 'renderMs'), this.row.renderMs)
        })
        QosMetricRowV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Draw and submit'),
          val: pipelineStageText(stageMetric(this.row, 'renderDrawMs'), this.row.renderDrawMs)
        })
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
    .padding(10)
    .borderRadius(12)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }
}

@ComponentV2
struct FrameTraceStageRowV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param stageKey: string = '';
  @Param stageKind: string = '';
  @Param stageN: number = 0;
  @Param p50Us: number | null = null;
  @Param p95Us: number | null = null;
  @Param p99Us: number | null = null;
  @Param latestNetUncUs: number = 0;
  @Param latestE2eUncUs: number = 0;
  @Param clockState: string = 'invalid';
  @Param clockUncUs: number = 0;

  private subtext(): string {
    const kindText: string = MeetingStrings.ftKindText(this.stageKind, this.stageN > 0);
    if (this.stageN <= 0) {
      return `${kindText} · n=0`;
    }
    let uncUs: number = 0;
    if (this.stageKey === 'networkOneWayUs') {
      uncUs = this.latestNetUncUs > 0 ? this.latestNetUncUs : (this.clockState === 'valid' ? this.clockUncUs : 0);
    } else if (this.stageKey === 'e2eCaptureToSubmitUs' || this.stageKey === 'e2eCaptureToDisplayUs') {
      uncUs = this.latestE2eUncUs > 0 ? this.latestE2eUncUs : (this.clockState === 'valid' ? this.clockUncUs : 0);
    }
    if (uncUs > 0) {
      return `${kindText} · n=${this.stageN} · ${FrameTraceSnapshotParser.formatUncertaintyUs(uncUs)}`;
    }
    return `${kindText} · n=${this.stageN}`;
  }

  build() {
    Column({ space: 2 }) {
      Row({ space: 6 }) {
        Text(MeetingStrings.ftStageLabel(this.stageKey))
          .fontSize(11.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)
        Text(
          this.stageN > 0
            ? `${FrameTraceSnapshotParser.formatUs(this.p50Us)} / ${FrameTraceSnapshotParser.formatUs(this.p95Us)} / ${FrameTraceSnapshotParser.formatUs(this.p99Us)}`
            : '-- / -- / --'
        )
          .fontSize(11)
          .fontFamily('monospace')
          .fontColor(paletteForMode(this.themeMode).text)
          .textAlign(TextAlign.End)
      }
      .width('100%')

      Text(this.subtext())
        .fontSize(10)
        .fontColor(paletteForMode(this.themeMode).textMuted)
        .width('100%')
    }
    .width('100%')
    .padding({ top: 3, bottom: 3 })
  }
}

@ComponentV2
export struct MeetingQosDrawerSheetV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param qosLatest: QosMetricsSnapshot = createEmptyQosSnapshot();
  @Param qosHistoryCount: number = 0;
  @Param qosHistory: Array<QosMetricsSnapshot> = [];
  @Param qosDrawerTab: QosDrawerTab = QosDrawerTab.OVERVIEW;
  @Param activeAudioRoute: AudioRouteKind = AudioRouteKind.SPEAKER;
  @Param diagnosticsCrashCount: number = 0;
  @Param meetingId: string = '';
  @Param connected: boolean = false;
  @Param bottomAvoidInsetVp: number = 0;
  @Param frameTraceSnapshot: FrameTraceSnapshotUi | null = null;
  @Param frameTraceMode: FrameTraceModeUi = FrameTraceModeUi.OFF;
  @Param selectedFrameTraceTrackSid: string = '';
  @Param qosUiRev: number = 0;
  @Param frameTraceUiRev: number = 0;

  @Event onSelectTab: (tab: QosDrawerTab) => void = (_tab: QosDrawerTab) => {};
  @Event onSelectFrameTraceMode: (mode: FrameTraceModeUi) => void = (_mode: FrameTraceModeUi) => {};
  @Event onRefreshFrameTrace: () => void = () => {};
  @Event onSelectFrameTraceTrack: (sid: string) => void = (_sid: string) => {};
  @Event onExportDiagnostics: () => void = () => {};

  @Local private qosBitratePeakText: string = '';
  @Local private qosRttPeakText: string = '';

  private qosCanvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private qosCanvasCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.qosCanvasSettings);
  private qosCanvasWidth: number = 0;
  private qosCanvasHeight: number = 0;
  private qosRttCanvasCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.qosCanvasSettings);
  private qosRttCanvasWidth: number = 0;
  private qosRttCanvasHeight: number = 0;

  aboutToAppear(): void {
    this.redrawSparklines();
  }

  @Monitor('qosUiRev', 'qosHistoryCount', 'qosDrawerTab')
  onQosDataUpdated(): void {
    if (this.qosDrawerTab === QosDrawerTab.OVERVIEW) {
      this.redrawSparklines();
    }
  }

  private redrawSparklines(): void {
    const nextBitratePeak: string = drawQosTrendCanvas(
      this.qosCanvasCtx, this.qosCanvasWidth, this.qosCanvasHeight, this.qosHistory, false);
    const nextRttPeak: string = drawQosTrendCanvas(
      this.qosRttCanvasCtx, this.qosRttCanvasWidth, this.qosRttCanvasHeight, this.qosHistory, true);
    if (this.qosBitratePeakText !== nextBitratePeak) {
      this.qosBitratePeakText = nextBitratePeak;
    }
    if (this.qosRttPeakText !== nextRttPeak) {
      this.qosRttPeakText = nextRttPeak;
    }
  }

  private resolveSelectedTrack(): FrameTraceTrackUi | null {
    const snap = this.frameTraceSnapshot;
    if (snap === null || snap.tracks.length === 0) {
      return null;
    }
    if (this.selectedFrameTraceTrackSid.length > 0) {
      for (let i: number = 0; i < snap.tracks.length; i++) {
        if (snap.tracks[i].trackSid === this.selectedFrameTraceTrackSid) {
          return snap.tracks[i];
        }
      }
    }
    for (let i: number = 0; i < snap.tracks.length; i++) {
      const t: FrameTraceTrackUi = snap.tracks[i];
      if (t.tracked && t.completedCount > 0) {
        return t;
      }
    }
    for (let i: number = 0; i < snap.tracks.length; i++) {
      if (snap.tracks[i].tracked) {
        return snap.tracks[i];
      }
    }
    return snap.tracks[0];
  }

  private ftEffectiveMode(): FrameTraceModeUi {
    return this.frameTraceSnapshot !== null ? this.frameTraceSnapshot.mode : this.frameTraceMode;
  }

  private ftModeBadgeLabel(): string {
    const mode: FrameTraceModeUi = this.ftEffectiveMode();
    const remMs: number = this.frameTraceSnapshot?.diagnosticRemainingMs ?? 0;
    const remSec: number = remMs > 0 ? Math.floor((remMs + 999) / 1000) : 0;
    if (mode === FrameTraceModeUi.DIAGNOSTIC && remSec > 0) {
      return MeetingStrings.ftModeDiagRem(remSec);
    }
    if (mode === FrameTraceModeUi.DIAGNOSTIC) {
      return MeetingStrings.ftModeDiagnostic();
    }
    if (mode === FrameTraceModeUi.NORMAL) {
      return MeetingStrings.ftModeNormal();
    }
    return MeetingStrings.ftModeOff();
  }

  private ftModeBadgeTone(): StatusBadgeTone {
    const mode: FrameTraceModeUi = this.ftEffectiveMode();
    if (mode === FrameTraceModeUi.NORMAL) {
      return StatusBadgeTone.SUCCESS;
    }
    if (mode === FrameTraceModeUi.DIAGNOSTIC) {
      return StatusBadgeTone.WARNING;
    }
    return StatusBadgeTone.ACCENT;
  }

  private ftGateBadgeTone(gate: string): StatusBadgeTone {
    if (gate === 'open' || gate === 'open_sfu_verified') {
      return StatusBadgeTone.SUCCESS;
    }
    if (gate === 'blocked_mixed_client') {
      return StatusBadgeTone.DANGER;
    }
    if (
      gate === 'blocked_no_local_trailer' ||
      gate === 'blocked_no_track_frame_id' ||
      gate === 'blocked_no_capable_peer'
    ) {
      return StatusBadgeTone.WARNING;
    }
    return StatusBadgeTone.ACCENT;
  }

  private ftResolvePeerForTrack(track: FrameTraceTrackUi | null): FrameTracePeerUi | null {
    const snap = this.frameTraceSnapshot;
    if (snap === null) {
      return null;
    }
    if (track !== null && track.participantSid.length > 0) {
      const matched: FrameTracePeerUi | null = FrameTraceSnapshotParser.findPeer(snap, track.participantSid);
      if (matched !== null) {
        return matched;
      }
    }
    return snap.peers.length > 0 ? snap.peers[0] : null;
  }

  private ftClockCardValue(track: FrameTraceTrackUi | null, peer: FrameTracePeerUi | null): string {
    const snap = this.frameTraceSnapshot;
    const hasPeerClock: boolean = peer !== null || (track !== null && track.latestFrame !== null);
    if (snap === null || (!snap.hasData && !hasPeerClock)) {
      return '--';
    }
    if (!hasPeerClock) {
      return MeetingStrings.ftClockWaiting();
    }
    const clockState: string = peer !== null
      ? peer.clockState
      : (track !== null && track.latestFrame !== null ? track.latestFrame.clockState : 'invalid');
    const clockStateText: string = MeetingStrings.ftClockText(clockState);
    const clockUncUs: number = peer !== null
      ? peer.clockUncertaintyUs
      : (track !== null && track.latestFrame !== null ? track.latestFrame.clockUncertaintyUs : 0);
    if (clockState === 'valid' || clockState === 'uncertain') {
      return `${clockStateText} (${FrameTraceSnapshotParser.formatUncertaintyUs(clockUncUs)})`;
    }
    return clockStateText;
  }

  private ftTrackStageCardText(track: FrameTraceTrackUi | null, stageKey: string): string {
    if (track === null) {
      return '--';
    }
    const stage: FrameTraceStageUi | null = FrameTraceSnapshotParser.findStage(track, stageKey);
    if (stage === null || stage.n <= 0) {
      return '--';
    }
    return FrameTraceSnapshotParser.formatUs(stage.p50Us);
  }

  private ftPresentationSummaryLine(track: FrameTraceTrackUi): string {
    const pc = track.presentationCounts;
    const parts: Array<string> = [
      `${MeetingStrings.ftPresStatusText('confirmed')}=${pc.confirmed}`,
      `${MeetingStrings.ftPresStatusText('timeout')}=${pc.timeout}`,
      `${MeetingStrings.ftPresStatusText('unsupported')}=${pc.unsupported}`,
      `${MeetingStrings.ftPresStatusText('superseded')}=${pc.superseded}`,
      `${MeetingStrings.ftPresStatusText('disjoint')}=${pc.disjoint}`,
      `${MeetingStrings.ftPresStatusText('occluded')}=${pc.occluded}`,
      `${MeetingStrings.ftPresStatusText('reset')}=${pc.reset}`,
      `${MeetingStrings.ftPresStatusText('pending')}=${pc.pending}`
    ];
    return `${MeetingStrings.ftPresCounts()}: ${parts.join(' · ')}`;
  }

  private ftLatestFrameSummary(track: FrameTraceTrackUi): string {
    if (track.latestFrame === null) {
      return '';
    }
    const lf = track.latestFrame;
    const lfStatus: string = MeetingStrings.ftPresStatusText(lf.presentationStatus);
    return `${MeetingStrings.ftLatestFrame()} #${lf.frameId} · ${lfStatus} · ` +
      `T01→T19 ${FrameTraceSnapshotParser.formatUs(lf.e2eCaptureToSubmitUs)} · ` +
      `T19→T20 ${FrameTraceSnapshotParser.formatUs(lf.submitToDisplayUs)} · ` +
      `T01→T20 ${FrameTraceSnapshotParser.formatUs(lf.e2eCaptureToDisplayUs)}`;
  }

  private remoteDiagnosticTracks(): Array<PipelineLatencySample> {
    return (this.qosLatest.pipelineLatencyV2 ?? []).filter((row: PipelineLatencySample): boolean => !row.local);
  }

  @Builder
  private tabChip(tab: QosDrawerTab, label: string) {
    Button(label)
      .height(32)
      .padding({ left: 10, right: 10 })
      .margin({ right: 6, bottom: 6 })
      .fontSize(12)
      .accessibilityText(label)
      .labelStyle({
        overflow: TextOverflow.Ellipsis,
        maxLines: 1,
        minFontSize: 9,
        maxFontSize: 12
      })
      .fontWeight(this.qosDrawerTab === tab ? FontWeight.Bold : FontWeight.Normal)
      .fontColor(
        this.qosDrawerTab === tab
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).textSub
      )
      .backgroundColor(
        this.qosDrawerTab === tab
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surfaceAlt
      )
      .borderRadius(999)
      .onClick(() => {
        this.onSelectTab(tab);
      })
  }

  @Builder
  private modeChip(mode: FrameTraceModeUi, label: string) {
    Button(label)
      .height(30)
      .padding({ left: 10, right: 10 })
      .margin({ right: 6, bottom: 6 })
      .fontSize(11)
      .accessibilityText(label)
      .labelStyle({
        overflow: TextOverflow.Ellipsis,
        maxLines: 1,
        minFontSize: 9,
        maxFontSize: 11
      })
      .fontWeight(this.frameTraceMode === mode ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(
        !this.connected
          ? paletteForMode(this.themeMode).textMuted
          : (this.frameTraceMode === mode
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).text)
      )
      .backgroundColor(
        this.frameTraceMode === mode
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surface
      )
      .border({
        width: 1,
        color: this.frameTraceMode === mode
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).border
      })
      .borderRadius(10)
      .enabled(this.connected)
      .onClick(() => {
        this.onSelectFrameTraceMode(mode);
      })
  }

  build() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Column({ space: 3 }) {
          Text(MeetingStrings.qosDrawerTitle())
            .fontSize(18)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
          Text(MeetingStrings.qosSamplingHint())
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).textSub)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        if (this.qosLatest.timestampMs > 0) {
          Text(MeetingStrings.qosQualityLabel(this.qosLatest.tier))
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(qosTierColor(this.qosLatest))
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(999)
            .padding({ top: 5, bottom: 5, left: 8, right: 8 })
        }
      }
      .width('100%')

      Flex({ direction: FlexDirection.Row, wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
        this.tabChip(QosDrawerTab.OVERVIEW, MeetingStrings.qosTabOverview())
        this.tabChip(QosDrawerTab.VIDEO, MeetingStrings.qosTabVideo())
        this.tabChip(QosDrawerTab.AUDIO, MeetingStrings.qosTabAudio())
        this.tabChip(QosDrawerTab.FRAME_TRACE, MeetingStrings.qosTabFrameTrace())
        this.tabChip(QosDrawerTab.DIAGNOSTICS, MeetingStrings.qosTabDiagnostics())
      }
      .width('100%')

      Row({ space: 5 }) {
        QosKpiCardV2({
          themeMode: this.themeMode,
          label: 'RTT',
          value: this.qosLatest.timestampMs > 0 ? formatLatencyMs(this.qosLatest.rttMs) : '—'
        })
        QosKpiCardV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Jitter'),
          value: this.qosLatest.timestampMs > 0 ? formatLatencyMs(this.qosLatest.jitterMs) : '—'
        })
        QosKpiCardV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Packet Loss'),
          value: this.qosLatest.timestampMs > 0 && this.qosLatest.packetLossPct >= 0
            ? `${this.qosLatest.packetLossPct.toFixed(1)}%` : MeetingStrings.qosUnavailable()
        })
        QosKpiCardV2({
          themeMode: this.themeMode,
          label: MeetingStrings.qosMetricLabel('Up / Down'),
          value: this.qosLatest.timestampMs > 0 && this.qosLatest.outboundBitrateKbps >= 0 &&
            this.qosLatest.inboundBitrateKbps >= 0
            ? `${Math.round(this.qosLatest.outboundBitrateKbps)} / ${Math.round(this.qosLatest.inboundBitrateKbps)} kbps` : MeetingStrings.qosUnavailable()
        })
      }
      .width('100%')

      Scroll() {
        Column({ space: 10 }) {
          if (this.qosDrawerTab === QosDrawerTab.OVERVIEW) {
            Column({ space: 6 }) {
              Text(MeetingStrings.qosTrendHeader())
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')

              Column() {
                if (this.qosBitratePeakText.length > 0) {
                  Text(this.qosBitratePeakText)
                    .width('100%')
                    .textAlign(TextAlign.End)
                    .fontSize(11)
                    .fontColor('#E2E8F0')
                    .padding({ left: 4, right: 4, bottom: 4 })
                    .maxLines(1)
                }
                Canvas(this.qosCanvasCtx)
                  .width('100%')
                  .layoutWeight(1)
                  .onReady(() => {
                    this.redrawSparklines();
                  })
                  .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
                    this.qosCanvasWidth = Number(newSize.width);
                    this.qosCanvasHeight = Number(newSize.height);
                    this.redrawSparklines();
                  })
              }
              .width('100%')
              .height(136)
              .padding({ top: 6, bottom: 6, left: 4, right: 4 })
              .borderRadius(12)
              .backgroundColor('#0E1520')
              .clip(true)

              Text(this.qosLatest.timestampMs > 0 && this.qosLatest.outboundBitrateKbps >= 0 &&
                this.qosLatest.inboundBitrateKbps >= 0
                ? MeetingStrings.qosBitrateLegend(
                  Math.round(this.qosLatest.outboundBitrateKbps), Math.round(this.qosLatest.inboundBitrateKbps))
                : MeetingStrings.qosUnavailable())
                .fontSize(11)
                .fontColor(paletteForMode(this.themeMode).textSub)
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

            Column({ space: 6 }) {
              Text(MeetingStrings.qosRttTrendHeader())
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).textSub)
              Column() {
                if (this.qosRttPeakText.length > 0) {
                  Text(this.qosRttPeakText)
                    .width('100%')
                    .textAlign(TextAlign.End)
                    .fontSize(11)
                    .fontColor('#E2E8F0')
                    .padding({ left: 4, right: 4, bottom: 4 })
                    .maxLines(1)
                }
                Canvas(this.qosRttCanvasCtx)
                  .width('100%')
                  .layoutWeight(1)
                  .onReady(() => {
                    this.redrawSparklines();
                  })
                  .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
                    this.qosRttCanvasWidth = Number(newSize.width);
                    this.qosRttCanvasHeight = Number(newSize.height);
                    this.redrawSparklines();
                  })
              }
              .width('100%')
              .height(116)
              .padding({ top: 6, bottom: 6, left: 4, right: 4 })
              .borderRadius(12)
              .backgroundColor('#0E1520')
              .clip(true)
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

            Column({ space: 6 }) {
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Available BWE'),
                val: this.qosLatest.timestampMs > 0 && this.qosLatest.availableSendBitrateKbps >= 0
                  ? `${Math.round(this.qosLatest.availableSendBitrateKbps)} kbps` : '—'
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Transport / Samples'),
                val: `${this.qosLatest.transportProtocol || '—'} · ${MeetingStrings.qosSamples(this.qosHistoryCount)}`
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Peer Connections'),
                val: `${this.qosLatest.successfulPeerConnectionCount ?? 0} / ${this.qosLatest.peerConnectionCount ?? 0}`
              })
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else if (this.qosDrawerTab === QosDrawerTab.VIDEO) {
            Text(MeetingStrings.qosMetricLabel('Video pipeline latency'))
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).text)
            if ((this.qosLatest.pipelineLatencyV2?.length ?? 0) === 0) {
              Text(MeetingStrings.qosMetricLabel('Waiting for video samples'))
                .fontColor(paletteForMode(this.themeMode).textSub)
            } else {
              Repeat<PipelineLatencySample>(this.qosLatest.pipelineLatencyV2 ?? [])
                .each((item: RepeatItem<PipelineLatencySample>) => {
                  PipelineTrackCardV2({
                    themeMode: this.themeMode,
                    row: item.item
                  })
                })
                .key((row: PipelineLatencySample): string => `${pipelineRowKey(row)}:${this.qosUiRev}`)
            }

            Column({ space: 6 }) {
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Send Video'),
                val: `${this.qosLatest.videoSendWidth ?? 0}x${this.qosLatest.videoSendHeight ?? 0} @ ${Math.round(this.qosLatest.encodeFps)} fps`
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Recv Video'),
                val: `${this.qosLatest.videoRecvWidth ?? 0}x${this.qosLatest.videoRecvHeight ?? 0} @ ${Math.round(this.qosLatest.decodeFps)} fps`
              })
              QosCodecRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Encoder'),
                codecImplText: formatCodecImplDisplay(
                  this.qosLatest.videoSendCodec ?? '',
                  this.qosLatest.videoEncoderImpl ?? ''
                ),
                hardwareAccelerated: this.qosLatest.powerEfficientEncoder === true
              })
              QosCodecRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Decoder'),
                codecImplText: formatCodecImplDisplay(
                  this.qosLatest.videoRecvCodec ?? '',
                  this.qosLatest.videoDecoderImpl ?? ''
                ),
                hardwareAccelerated: this.qosLatest.powerEfficientDecoder === true
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Freezes / Dropped'),
                val: `${this.qosLatest.videoFreezeCount ?? 0} / ${this.qosLatest.videoFramesDropped ?? 0}`
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Quality Limit'),
                val: this.qosLatest.qualityLimitationReason || 'none'
              })
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else if (this.qosDrawerTab === QosDrawerTab.AUDIO) {
            Column({ space: 6 }) {
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Room audio playout'),
                val: pipelineStageText(this.qosLatest.audioPlayoutStage, this.qosLatest.audioPlayoutMs ?? -1)
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Audio Codec'),
                val: this.qosLatest.audioCodec || 'opus/48000'
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Audio Route'),
                val: this.activeAudioRoute
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Jitter Buffer'),
                val: this.qosLatest.timestampMs > 0 && (this.qosLatest.audioJitterBufferDelayMs ?? -1) >= 0
                  ? `${(this.qosLatest.audioJitterBufferDelayMs ?? -1).toFixed(1)} ms` : MeetingStrings.qosUnavailable()
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('PLC Concealment Rate'),
                val: this.qosLatest.timestampMs > 0 && (this.qosLatest.audioConcealmentPct ?? -1) >= 0
                  ? `${(this.qosLatest.audioConcealmentPct ?? -1).toFixed(2)}%` : MeetingStrings.qosUnavailable()
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Concealed / Total'),
                val: formatAudioConcealmentSummary(
                  this.qosLatest.audioConcealedSamples ?? 0,
                  this.qosLatest.audioTotalSamples ?? 0
                )
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Rx / Tx Packets'),
                val: `${this.qosLatest.inboundPacketsReceived ?? 0} / ${this.qosLatest.outboundPacketsSent ?? 0}`
              })
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          } else if (this.qosDrawerTab === QosDrawerTab.FRAME_TRACE) {
            Column({ space: 10 }) {
              Column({ space: 8 }) {
                Row({ space: 6 }) {
                  Text(MeetingStrings.ftTitle())
                    .fontSize(13)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(paletteForMode(this.themeMode).text)
                    .layoutWeight(1)
                  StatusBadgePillV2({
                    themeMode: this.themeMode,
                    text: this.ftModeBadgeLabel(),
                    tone: this.ftModeBadgeTone()
                  })
                  Button(MeetingStrings.ftRefresh())
                    .height(26)
                    .padding({ left: 10, right: 10 })
                    .fontSize(11)
                    .accessibilityText(MeetingStrings.ftRefresh())
                    .fontColor(this.connected
                      ? paletteForMode(this.themeMode).text
                      : paletteForMode(this.themeMode).textMuted)
                    .backgroundColor(paletteForMode(this.themeMode).surface)
                    .border({ width: 1, color: paletteForMode(this.themeMode).border })
                    .borderRadius(999)
                    .enabled(this.connected)
                    .onClick(() => {
                      this.onRefreshFrameTrace();
                    })
                }
                .width('100%')
                .alignItems(VerticalAlign.Center)

                Flex({ direction: FlexDirection.Row, wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
                  this.modeChip(FrameTraceModeUi.OFF, MeetingStrings.ftModeOff())
                  this.modeChip(FrameTraceModeUi.NORMAL, MeetingStrings.ftModeNormal())
                  this.modeChip(FrameTraceModeUi.DIAGNOSTIC, MeetingStrings.ftModeDiagnostic())
                }
                .width('100%')

                Row({ space: 8 }) {
                  Text(MeetingStrings.ftGateLabel())
                    .fontSize(11.5)
                    .fontColor(paletteForMode(this.themeMode).textSub)
                    .layoutWeight(1)
                  StatusBadgePillV2({
                    themeMode: this.themeMode,
                    text: MeetingStrings.ftGateText(this.frameTraceSnapshot?.trailerGate ?? 'disabled'),
                    tone: this.ftGateBadgeTone(this.frameTraceSnapshot?.trailerGate ?? 'disabled')
                  })
                }
                .width('100%')
                .alignItems(VerticalAlign.Center)

                Text(MeetingStrings.ftGateHint(this.frameTraceSnapshot?.trailerGate ?? 'disabled'))
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).textSub)
                  .width('100%')

                if (this.frameTraceMode === FrameTraceModeUi.OFF) {
                  Text(MeetingStrings.ftOffHint())
                    .fontSize(10.5)
                    .fontColor(paletteForMode(this.themeMode).textMuted)
                    .width('100%')
                }

                Text(MeetingStrings.ftPlatformHint())
                  .fontSize(10.5)
                  .fontColor(paletteForMode(this.themeMode).textMuted)
                  .width('100%')
              }
              .width('100%')
              .padding(10)
              .borderRadius(12)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

              if (this.frameTraceSnapshot !== null && this.frameTraceSnapshot.tracks.length > 1) {
                Flex({ direction: FlexDirection.Row, wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
                  Repeat<FrameTraceTrackUi>(this.frameTraceSnapshot.tracks)
                    .each((item: RepeatItem<FrameTraceTrackUi>) => {
                      Button(`${item.item.trackSid}${item.item.tracked ? MeetingStrings.ftTrackedSuffix() : ''}`)
                        .height(28)
                        .padding({ left: 10, right: 10 })
                        .margin({ right: 6, bottom: 6 })
                        .fontSize(11)
                        .accessibilityText(`${item.item.trackSid}${item.item.tracked ? MeetingStrings.ftTrackedSuffix() : ''}`)
                        .labelStyle({
                          overflow: TextOverflow.Ellipsis,
                          maxLines: 1,
                          minFontSize: 9,
                          maxFontSize: 11
                        })
                        .fontColor(
                          item.item.trackSid === this.resolveSelectedTrack()?.trackSid
                            ? paletteForMode(this.themeMode).onAccent
                            : paletteForMode(this.themeMode).text
                        )
                        .backgroundColor(
                          item.item.trackSid === this.resolveSelectedTrack()?.trackSid
                            ? paletteForMode(this.themeMode).accent
                            : paletteForMode(this.themeMode).surfaceAlt
                        )
                        .border({
                          width: 1,
                          color: item.item.trackSid === this.resolveSelectedTrack()?.trackSid
                            ? paletteForMode(this.themeMode).accent
                            : paletteForMode(this.themeMode).border
                        })
                        .borderRadius(999)
                        .onClick(() => {
                          this.onSelectFrameTraceTrack(item.item.trackSid);
                        })
                    })
                    .key((t: FrameTraceTrackUi): string => `${t.trackSid}:${t.completedCount}:${t.tracked ? 1 : 0}`)
                }
                .width('100%')
              }

              Row({ space: 6 }) {
                QosKpiCardV2({
                  themeMode: this.themeMode,
                  label: MeetingStrings.ftClockLabel(),
                  value: this.ftClockCardValue(
                    this.resolveSelectedTrack(),
                    this.ftResolvePeerForTrack(this.resolveSelectedTrack())
                  )
                })
                QosKpiCardV2({
                  themeMode: this.themeMode,
                  label: MeetingStrings.ftE2eSubmit(),
                  value: this.ftTrackStageCardText(this.resolveSelectedTrack(), 'e2eCaptureToSubmitUs')
                })
              }
              .width('100%')

              Row({ space: 6 }) {
                QosKpiCardV2({
                  themeMode: this.themeMode,
                  label: MeetingStrings.ftE2eDisplay(),
                  value: this.ftTrackStageCardText(this.resolveSelectedTrack(), 'e2eCaptureToDisplayUs')
                })
                QosKpiCardV2({
                  themeMode: this.themeMode,
                  label: MeetingStrings.ftPresentDelta(),
                  value: this.ftTrackStageCardText(this.resolveSelectedTrack(), 'submitToDisplayUs')
                })
              }
              .width('100%')

              if (this.resolveSelectedTrack()?.trailerStripped === true) {
                Text(MeetingStrings.ftTrailerStripped())
                  .fontSize(11)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(paletteForMode(this.themeMode).danger)
                  .width('100%')
              }

              if (
                this.ftResolvePeerForTrack(this.resolveSelectedTrack()) !== null &&
                (this.ftResolvePeerForTrack(this.resolveSelectedTrack())?.clockState ?? 'invalid') !== 'valid'
              ) {
                Text(
                  MeetingStrings.ftClockNotValidHint(
                    MeetingStrings.ftClockText(
                      this.ftResolvePeerForTrack(this.resolveSelectedTrack())?.clockState ?? 'invalid'
                    ),
                    this.ftResolvePeerForTrack(this.resolveSelectedTrack())?.acceptedClockSamples ?? 0
                  )
                )
                  .fontSize(11)
                  .fontColor(paletteForMode(this.themeMode).warning)
                  .width('100%')
              }

              if (this.resolveSelectedTrack() !== null) {
                Column({ space: 6 }) {
                  Text(MeetingStrings.ftStagesTitle())
                    .fontSize(12.5)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(paletteForMode(this.themeMode).text)
                    .width('100%')
                  Text(MeetingStrings.ftNoSumNote())
                    .fontSize(10.5)
                    .fontColor(paletteForMode(this.themeMode).textMuted)
                    .width('100%')
                  Repeat<FrameTraceStageUi>((this.resolveSelectedTrack() as FrameTraceTrackUi).stages)
                    .each((item: RepeatItem<FrameTraceStageUi>) => {
                      FrameTraceStageRowV2({
                        themeMode: this.themeMode,
                        stageKey: item.item.key,
                        stageKind: item.item.kind,
                        stageN: item.item.n,
                        p50Us: item.item.p50Us,
                        p95Us: item.item.p95Us,
                        p99Us: item.item.p99Us,
                        latestNetUncUs: this.resolveSelectedTrack()?.latestFrame?.networkUncertaintyUs ?? 0,
                        latestE2eUncUs: this.resolveSelectedTrack()?.latestFrame?.e2eUncertaintyUs ?? 0,
                        clockState: this.ftResolvePeerForTrack(this.resolveSelectedTrack())?.clockState ?? 'invalid',
                        clockUncUs: this.ftResolvePeerForTrack(this.resolveSelectedTrack())?.clockUncertaintyUs ?? 0
                      })
                    })
                    .key((st: FrameTraceStageUi): string =>
                      `${st.key}:${st.n}:${st.p50Us ?? -1}:${st.p95Us ?? -1}:${this.frameTraceUiRev}`)
                }
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              } else if (this.frameTraceSnapshot !== null && this.frameTraceSnapshot.hasData) {
                Column({ space: 6 }) {
                  Text(MeetingStrings.ftNoTracks())
                    .fontSize(11.5)
                    .fontColor(paletteForMode(this.themeMode).textSub)
                    .width('100%')
                }
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              }

              if (this.frameTraceSnapshot !== null && this.frameTraceSnapshot.hasData) {
                Column({ space: 6 }) {
                  Text(MeetingStrings.ftCountersTitle())
                    .fontSize(12.5)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(paletteForMode(this.themeMode).text)
                    .width('100%')
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.ftTxSent(),
                    val: `${this.frameTraceSnapshot.counters.txSentFrames} / ${this.frameTraceSnapshot.counters.txSentBatches}`
                  })
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.ftRxMatched(),
                    val: `${this.frameTraceSnapshot.counters.rxMatched} / ${this.frameTraceSnapshot.counters.rxTrailersSeen}`
                  })
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.ftMissing(),
                    val: `${this.frameTraceSnapshot.counters.rxMissingTrailer}/${this.frameTraceSnapshot.counters.rxMissingTx}/${this.frameTraceSnapshot.counters.rxExpired}`
                  })
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.ftDropped(),
                    val: `${this.frameTraceSnapshot.counters.txDroppedCaptureOverwrite}/${this.frameTraceSnapshot.counters.txDroppedCapacity}/${this.frameTraceSnapshot.counters.txBudgetDropped}/${this.frameTraceSnapshot.counters.recorderDropped}`
                  })
                  if (this.resolveSelectedTrack() !== null) {
                    Text(this.ftPresentationSummaryLine(this.resolveSelectedTrack() as FrameTraceTrackUi))
                      .fontSize(10.5)
                      .fontColor(paletteForMode(this.themeMode).textSub)
                      .width('100%')
                    if ((this.resolveSelectedTrack()?.latestFrame ?? null) !== null) {
                      Text(this.ftLatestFrameSummary(this.resolveSelectedTrack() as FrameTraceTrackUi))
                        .fontSize(10.5)
                        .fontColor(paletteForMode(this.themeMode).textSub)
                        .width('100%')
                    }
                  }
                }
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              }

              Text(MeetingStrings.ftUnavailableNote())
                .fontSize(10.5)
                .fontColor(paletteForMode(this.themeMode).textMuted)
                .width('100%')
            }
            .width('100%')
          } else {
            Repeat<PipelineLatencySample>(this.remoteDiagnosticTracks())
              .each((item: RepeatItem<PipelineLatencySample>) => {
                Column({ space: 6 }) {
                  Text(MeetingStrings.pipelineTrackLabelByIndex(item.item.local, item.item.trackIndex ?? 0, item.item.trackRef ?? ''))
                    .fontSize(12)
                    .fontColor(paletteForMode(this.themeMode).text)
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.qosMetricLabel('Render: decode to submit'),
                    val: pipelineStageText(stageMetric(item.item, 'renderMs'), item.item.renderMs)
                  })
                  QosMetricRowV2({
                    themeMode: this.themeMode,
                    label: MeetingStrings.qosMetricLabel('Draw and submit'),
                    val: pipelineStageText(stageMetric(item.item, 'renderDrawMs'), item.item.renderDrawMs)
                  })
                }
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              })
              .key((row: PipelineLatencySample): string => `${pipelineRowKey(row)}:diag:${this.qosUiRev}`)
            Column({ space: 6 }) {
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Peer Connections'),
                val: `${this.qosLatest.successfulPeerConnectionCount ?? 0} / ${this.qosLatest.peerConnectionCount ?? 0}`
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Crash / Fault Records'),
                val: `${this.diagnosticsCrashCount}`
              })
              QosMetricRowV2({
                themeMode: this.themeMode,
                label: MeetingStrings.qosMetricLabel('Meeting ID'),
                val: this.meetingId.length > 0 ? CohavoraLogger.ref(this.meetingId) : '—'
              })
            }
            .width('100%')
            .padding(10)
            .borderRadius(12)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            CohavoraPrimaryButton({
              label: MeetingStrings.qosExportDiagnosticsBtn(),
              onAction: () => {
                this.onExportDiagnostics();
              }
            })
          }
        }
        .width('100%')
        .padding({ bottom: Math.max(16, this.bottomAvoidInsetVp) })
      }
      .constraintSize({ maxHeight: 480 })
      .align(Alignment.TopStart)
      .scrollBar(BarState.Off)
    }
    .width('100%')
    .padding(18)
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }
}
