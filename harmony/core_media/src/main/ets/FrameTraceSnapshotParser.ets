// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import {
  FrameTraceCountersUi,
  FrameTraceLatestFrameUi,
  FrameTraceModeUi,
  FrameTracePeerUi,
  FrameTracePresentationCountsUi,
  FrameTraceSnapshotUi,
  FrameTraceStageUi,
  FrameTraceTrackUi,
  createEmptyFrameTraceCounters,
  createEmptyFrameTracePresentationCounts,
  frameTraceModeWireName,
  parseFrameTraceModeName
} from 'core_model';

const MAX_SNAPSHOT_JSON_BYTES: number = 128 * 1024;
const MAX_PEERS: number = 64;
const MAX_TRACKS: number = 32;
const MAX_LATENCY_ABS_US: number = 3600000000;
const MAX_DIAGNOSTIC_REM_MS: number = 86400000;

export const FRAME_TRACE_STAGE_ORDER: Array<string> = [
  'rtcPreprocessUs',
  'encoderWaitUs',
  'encodeUs',
  'encodeToTrailerUs',
  'trailerToFirstRtpUs',
  'networkOneWayUs',
  'rxSpanUs',
  'lastRtpToTrailerUs',
  'trailerToDecodeUs',
  'decodeUs',
  'decodeDeliveryUs',
  'renderQueueUs',
  'rxTrailerToSubmitUs',
  'submitToDisplayUs',
  'e2eCaptureToSubmitUs',
  'e2eCaptureToDisplayUs'
];

const ALLOWED_GATES: Set<string> = new Set<string>([
  'disabled',
  'open',
  'open_sfu_verified',
  'blocked_no_local_trailer',
  'blocked_no_track_frame_id',
  'blocked_no_capable_peer',
  'blocked_mixed_client'
]);

const ALLOWED_CLOCK_STATES: Set<string> = new Set<string>([
  'warming_up',
  'valid',
  'uncertain',
  'stale',
  'invalid'
]);

const ALLOWED_PRES_STATUSES: Set<string> = new Set<string>([
  'pending',
  'confirmed',
  'superseded',
  'disjoint',
  'occluded',
  'timeout',
  'unsupported',
  'reset'
]);

const ALLOWED_PRES_SOURCES: Set<string> = new Set<string>([
  'none',
  'dxgi_frame_statistics',
  'wayland_presentation_time',
  'metal_presented_time',
  'external_native'
]);

const CANONICAL_UNAVAILABLE_STAGES: Array<string> = [
  'camera_sensor',
  'nic_egress_pacer',
  'sfu_split',
  'jitter_buffer_exclusive',
  'gpu_execution',
  'display_photons'
];

const OPAQUE_SID_REGEX: RegExp = /^[A-Za-z0-9_-]{1,64}$/;

export class FrameTraceSnapshotParser {
  public static isSafeOpaqueSid(value: string): boolean {
    return OPAQUE_SID_REGEX.test(value);
  }

  public static formatUs(us: number | null): string {
    if (us === null || !Number.isFinite(us)) {
      return '--';
    }
    if (Math.abs(us) < 1000) {
      return `${Math.trunc(us)} µs`;
    }
    return `${(us / 1000.0).toFixed(2)} ms`;
  }

  public static formatUncertaintyUs(us: number): string {
    if (!Number.isFinite(us)) {
      return '±0 µs';
    }
    const clamped: number = Math.max(0, Math.min(MAX_LATENCY_ABS_US, Math.trunc(us)));
    return `±${FrameTraceSnapshotParser.formatUs(clamped)}`;
  }

  public static findStage(track: FrameTraceTrackUi, key: string): FrameTraceStageUi | null {
    for (let i: number = 0; i < track.stages.length; i++) {
      if (track.stages[i].key === key) {
        return track.stages[i];
      }
    }
    return null;
  }

  public static findPeer(snapshot: FrameTraceSnapshotUi, participantSid: string): FrameTracePeerUi | null {
    for (let i: number = 0; i < snapshot.peers.length; i++) {
      if (snapshot.peers[i].participantSid === participantSid) {
        return snapshot.peers[i];
      }
    }
    return null;
  }

  private static utf8ByteLength(text: string): number {
    let bytes: number = 0;
    for (let i: number = 0; i < text.length; i++) {
      const code: number = text.charCodeAt(i);
      if (code <= 0x7F) {
        bytes += 1;
      } else if (code <= 0x7FF) {
        bytes += 2;
      } else if (code >= 0xD800 && code <= 0xDBFF && i + 1 < text.length) {
        const next: number = text.charCodeAt(i + 1);
        if (next >= 0xDC00 && next <= 0xDFFF) {
          bytes += 4;
          i += 1;
          continue;
        }
        bytes += 3;
      } else {
        bytes += 3;
      }
    }
    return bytes;
  }

  private static defaultStageKind(stageKey: string): string {
    if (stageKey === 'submitToDisplayUs') {
      return 'estimated_native_presentation';
    }
    if (
      stageKey === 'networkOneWayUs' ||
      stageKey === 'e2eCaptureToSubmitUs' ||
      stageKey === 'e2eCaptureToDisplayUs'
    ) {
      return 'estimated';
    }
    return 'measured';
  }

  private static allowStageKind(kind: string, stageKey: string): string {
    if (
      kind === 'measured' ||
      kind === 'estimated' ||
      kind === 'estimated_native_presentation'
    ) {
      return kind;
    }
    return FrameTraceSnapshotParser.defaultStageKind(stageKey);
  }

  private static asRecord(val: Object | null | undefined): Record<string, Object> | null {
    if (val === null || val === undefined || typeof val !== 'object' || Array.isArray(val)) {
      return null;
    }
    return val as Record<string, Object>;
  }

  private static readString(obj: Record<string, Object>, key: string): string {
    const val: Object | undefined = obj[key];
    return typeof val === 'string' ? val : '';
  }

  private static readBool(obj: Record<string, Object>, key: string, defVal: boolean = false): boolean {
    const val: Object | undefined = obj[key];
    return typeof val === 'boolean' ? val : defVal;
  }

  private static readExactInt(val: Object | null | undefined): number | null {
    if (typeof val !== 'number' || !Number.isFinite(val) || !Number.isInteger(val)) {
      return null;
    }
    if (Math.abs(val) > Number.MAX_SAFE_INTEGER) {
      return null;
    }
    return val;
  }

  private static readUnsigned(
    obj: Record<string, Object>,
    key: string,
    defVal: number = 0,
    maxVal: number = Number.MAX_SAFE_INTEGER
  ): number {
    const parsed: number | null = FrameTraceSnapshotParser.readExactInt(obj[key]);
    if (parsed === null || parsed < 0) {
      return defVal;
    }
    return Math.min(parsed, maxVal);
  }

  private static readSignedOpt(obj: Record<string, Object>, key: string): number | null {
    const parsed: number | null = FrameTraceSnapshotParser.readExactInt(obj[key]);
    if (parsed === null || parsed < -MAX_LATENCY_ABS_US || parsed > MAX_LATENCY_ABS_US) {
      return null;
    }
    return parsed;
  }

  public static parse(raw: string | null | undefined): FrameTraceSnapshotUi | null {
    if (raw === null || raw === undefined || raw.length === 0) {
      return null;
    }
    if (FrameTraceSnapshotParser.utf8ByteLength(raw) > MAX_SNAPSHOT_JSON_BYTES) {
      return null;
    }

    let parsedRoot: Object | null = null;
    try {
      parsedRoot = JSON.parse(raw);
    } catch (_err) {
      return null;
    }
    const root: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(parsedRoot);
    if (root === null) {
      return null;
    }

    if (Object.keys(root).indexOf('version') >= 0) {
      const ver: number | null = FrameTraceSnapshotParser.readExactInt(root['version']);
      if (ver !== 1) {
        return null;
      }
    }

    const mode: FrameTraceModeUi | null = parseFrameTraceModeName(FrameTraceSnapshotParser.readString(root, 'mode'));
    if (mode === null) {
      return null;
    }
    const diagnosticRemainingMs: number = FrameTraceSnapshotParser.readUnsigned(
      root,
      'diagnosticRemainingMs',
      0,
      MAX_DIAGNOSTIC_REM_MS
    );
    const rawGate: string = FrameTraceSnapshotParser.readString(root, 'trailerGate');
    const trailerGate: string = ALLOWED_GATES.has(rawGate) ? rawGate : 'disabled';

    const cObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(root['counters']);
    const counters: FrameTraceCountersUi = cObj !== null
      ? {
        txSentBatches: FrameTraceSnapshotParser.readUnsigned(cObj, 'txSentBatches'),
        txSentFrames: FrameTraceSnapshotParser.readUnsigned(cObj, 'txSentFrames'),
        txDroppedCaptureOverwrite: FrameTraceSnapshotParser.readUnsigned(cObj, 'txDroppedCaptureOverwrite'),
        txDroppedCapacity: FrameTraceSnapshotParser.readUnsigned(cObj, 'txDroppedCapacity'),
        txBudgetDropped: FrameTraceSnapshotParser.readUnsigned(cObj, 'txBudgetDropped'),
        rxTrailersSeen: FrameTraceSnapshotParser.readUnsigned(cObj, 'rxTrailersSeen'),
        rxMatched: FrameTraceSnapshotParser.readUnsigned(cObj, 'rxMatched'),
        rxMissingTrailer: FrameTraceSnapshotParser.readUnsigned(cObj, 'rxMissingTrailer'),
        rxMissingTx: FrameTraceSnapshotParser.readUnsigned(cObj, 'rxMissingTx'),
        rxExpired: FrameTraceSnapshotParser.readUnsigned(cObj, 'rxExpired'),
        recorderDropped: FrameTraceSnapshotParser.readUnsigned(cObj, 'recorderDropped')
      }
      : createEmptyFrameTraceCounters();

    const peers: Array<FrameTracePeerUi> = [];
    const peersObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(root['peers']);
    if (peersObj !== null) {
      const peerKeys: Array<string> = Object.keys(peersObj)
        .filter((sid: string): boolean =>
          FrameTraceSnapshotParser.isSafeOpaqueSid(sid) &&
          FrameTraceSnapshotParser.asRecord(peersObj[sid]) !== null
        )
        .sort();
      const peerLimit: number = Math.min(MAX_PEERS, peerKeys.length);
      for (let i: number = 0; i < peerLimit; i++) {
        const sid: string = peerKeys[i];
        const p: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(peersObj[sid]);
        if (p === null) {
          continue;
        }
        const cs: string = FrameTraceSnapshotParser.readString(p, 'clockState');
        peers.push({
          participantSid: sid,
          capKnown: FrameTraceSnapshotParser.readBool(p, 'capKnown'),
          ft: FrameTraceSnapshotParser.readBool(p, 'ft'),
          rx: FrameTraceSnapshotParser.readBool(p, 'rx'),
          clk: FrameTraceSnapshotParser.readBool(p, 'clk'),
          pres: FrameTraceSnapshotParser.readBool(p, 'pres'),
          clockState: ALLOWED_CLOCK_STATES.has(cs) ? cs : 'invalid',
          clockUncertaintyUs: FrameTraceSnapshotParser.readUnsigned(
            p,
            'clockUncertaintyUs',
            0,
            MAX_LATENCY_ABS_US
          ),
          acceptedClockSamples: FrameTraceSnapshotParser.readUnsigned(p, 'acceptedClockSamples')
        });
      }
    }

    const tracks: Array<FrameTraceTrackUi> = [];
    const tracksObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(root['tracks']);
    if (tracksObj !== null) {
      const trackKeys: Array<string> = Object.keys(tracksObj)
        .filter((sid: string): boolean =>
          FrameTraceSnapshotParser.isSafeOpaqueSid(sid) &&
          FrameTraceSnapshotParser.asRecord(tracksObj[sid]) !== null
        )
        .sort();
      const trackLimit: number = Math.min(MAX_TRACKS, trackKeys.length);
      for (let i: number = 0; i < trackLimit; i++) {
        const sid: string = trackKeys[i];
        const t: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(tracksObj[sid]);
        if (t === null) {
          continue;
        }
        const rawPsid: string = FrameTraceSnapshotParser.readString(t, 'participantSid');
        const psid: string = FrameTraceSnapshotParser.isSafeOpaqueSid(rawPsid) ? rawPsid : '';

        const pcObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(t['presentationCounts']);
        const presCounts: FrameTracePresentationCountsUi = pcObj !== null
          ? {
            pending: FrameTraceSnapshotParser.readUnsigned(pcObj, 'pending'),
            confirmed: FrameTraceSnapshotParser.readUnsigned(pcObj, 'confirmed'),
            superseded: FrameTraceSnapshotParser.readUnsigned(pcObj, 'superseded'),
            disjoint: FrameTraceSnapshotParser.readUnsigned(pcObj, 'disjoint'),
            occluded: FrameTraceSnapshotParser.readUnsigned(pcObj, 'occluded'),
            timeout: FrameTraceSnapshotParser.readUnsigned(pcObj, 'timeout'),
            unsupported: FrameTraceSnapshotParser.readUnsigned(pcObj, 'unsupported'),
            reset: FrameTraceSnapshotParser.readUnsigned(pcObj, 'reset')
          }
          : createEmptyFrameTracePresentationCounts();

        const stObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(t['stages']);
        const stages: Array<FrameTraceStageUi> = [];
        for (let sIdx: number = 0; sIdx < FRAME_TRACE_STAGE_ORDER.length; sIdx++) {
          const stageKey: string = FRAME_TRACE_STAGE_ORDER[sIdx];
          const item: Record<string, Object> | null =
            stObj !== null ? FrameTraceSnapshotParser.asRecord(stObj[stageKey]) : null;
          if (item !== null) {
            const kind: string = FrameTraceSnapshotParser.allowStageKind(
              FrameTraceSnapshotParser.readString(item, 'kind'),
              stageKey
            );
            const n: number = FrameTraceSnapshotParser.readUnsigned(item, 'n');
            const p50: number | null = FrameTraceSnapshotParser.readSignedOpt(item, 'p50Us');
            const p95: number | null = FrameTraceSnapshotParser.readSignedOpt(item, 'p95Us');
            const p99: number | null = FrameTraceSnapshotParser.readSignedOpt(item, 'p99Us');
            if (n > 0 && (p50 !== null || p95 !== null || p99 !== null)) {
              stages.push({
                key: stageKey,
                kind: kind,
                n: n,
                p50Us: p50,
                p95Us: p95,
                p99Us: p99
              });
            } else {
              stages.push({
                key: stageKey,
                kind: kind,
                n: 0,
                p50Us: null,
                p95Us: null,
                p99Us: null
              });
            }
          } else {
            stages.push({
              key: stageKey,
              kind: FrameTraceSnapshotParser.defaultStageKind(stageKey),
              n: 0,
              p50Us: null,
              p95Us: null,
              p99Us: null
            });
          }
        }

        const lfObj: Record<string, Object> | null = FrameTraceSnapshotParser.asRecord(t['latestFrame']);
        let latestFrame: FrameTraceLatestFrameUi | null = null;
        if (lfObj !== null) {
          const lfClock: string = FrameTraceSnapshotParser.readString(lfObj, 'clockState');
          const lfPresStatus: string = FrameTraceSnapshotParser.readString(lfObj, 'presentationStatus');
          const lfPresSource: string = FrameTraceSnapshotParser.readString(lfObj, 'presentationSource');
          latestFrame = {
            frameId: FrameTraceSnapshotParser.readUnsigned(lfObj, 'frameId'),
            clockState: ALLOWED_CLOCK_STATES.has(lfClock) ? lfClock : 'invalid',
            clockUncertaintyUs: FrameTraceSnapshotParser.readUnsigned(
              lfObj,
              'clockUncertaintyUs',
              0,
              MAX_LATENCY_ABS_US
            ),
            e2eUncertaintyUs: FrameTraceSnapshotParser.readUnsigned(
              lfObj,
              'e2eUncertaintyUs',
              0,
              MAX_LATENCY_ABS_US
            ),
            networkUncertaintyUs: FrameTraceSnapshotParser.readUnsigned(
              lfObj,
              'networkUncertaintyUs',
              0,
              MAX_LATENCY_ABS_US
            ),
            presentationStatus: ALLOWED_PRES_STATUSES.has(lfPresStatus) ? lfPresStatus : 'unsupported',
            presentationSource: ALLOWED_PRES_SOURCES.has(lfPresSource) ? lfPresSource : 'none',
            presentId: FrameTraceSnapshotParser.readUnsigned(lfObj, 'presentId'),
            rxPkts: FrameTraceSnapshotParser.readUnsigned(lfObj, 'rxPkts'),
            txPkts: FrameTraceSnapshotParser.readUnsigned(lfObj, 'txPkts'),
            e2eCaptureToSubmitUs: FrameTraceSnapshotParser.readSignedOpt(lfObj, 'e2eCaptureToSubmitUs'),
            e2eCaptureToDisplayUs: FrameTraceSnapshotParser.readSignedOpt(lfObj, 'e2eCaptureToDisplayUs'),
            submitToDisplayUs: FrameTraceSnapshotParser.readSignedOpt(lfObj, 'submitToDisplayUs'),
            networkOneWayUs: FrameTraceSnapshotParser.readSignedOpt(lfObj, 'networkOneWayUs')
          };
        }

        tracks.push({
          trackSid: sid,
          participantSid: psid,
          tracked: FrameTraceSnapshotParser.readBool(t, 'tracked'),
          trailerStripped: FrameTraceSnapshotParser.readBool(t, 'trailerStripped'),
          rxTrailersMatched: FrameTraceSnapshotParser.readUnsigned(t, 'rxTrailersMatched'),
          completedCount: FrameTraceSnapshotParser.readUnsigned(t, 'completedCount'),
          presentationCounts: presCounts,
          stages: stages,
          latestFrame: latestFrame
        });
      }
    }

    const uaRaw: Object | undefined = root['unavailableStages'];
    let unavailableStages: Array<string>;
    if (Array.isArray(uaRaw)) {
      const present: Set<string> = new Set<string>();
      const uaList: Array<Object> = uaRaw as Array<Object>;
      for (let i: number = 0; i < uaList.length; i++) {
        if (typeof uaList[i] === 'string') {
          present.add(uaList[i] as string);
        }
      }
      unavailableStages = CANONICAL_UNAVAILABLE_STAGES.filter((name: string): boolean => present.has(name));
    } else {
      unavailableStages = CANONICAL_UNAVAILABLE_STAGES.slice(0);
    }

    const hasCounterActivity: boolean =
      counters.txSentBatches > 0 ||
      counters.txSentFrames > 0 ||
      counters.txDroppedCaptureOverwrite > 0 ||
      counters.txDroppedCapacity > 0 ||
      counters.txBudgetDropped > 0 ||
      counters.rxTrailersSeen > 0 ||
      counters.rxMatched > 0 ||
      counters.rxMissingTrailer > 0 ||
      counters.rxMissingTx > 0 ||
      counters.rxExpired > 0 ||
      counters.recorderDropped > 0;

    const hasData: boolean =
      mode !== FrameTraceModeUi.OFF ||
      tracks.length > 0 ||
      peers.length > 0 ||
      hasCounterActivity;

    return {
      version: 1,
      mode: mode,
      diagnosticRemainingMs: diagnosticRemainingMs,
      trailerGate: trailerGate,
      counters: counters,
      peers: peers,
      tracks: tracks,
      unavailableStages: unavailableStages,
      hasData: hasData
    };
  }

  public static toSanitizedJson(snapshot: FrameTraceSnapshotUi): Record<string, Object | null> {
    const root: Record<string, Object | null> = {};
    root['version'] = 1;
    root['mode'] = frameTraceModeWireName(snapshot.mode);
    root['diagnosticRemainingMs'] = snapshot.diagnosticRemainingMs;
    root['trailerGate'] = snapshot.trailerGate;

    const c = snapshot.counters;
    const countersObj: Record<string, Object> = {};
    countersObj['txSentBatches'] = c.txSentBatches;
    countersObj['txSentFrames'] = c.txSentFrames;
    countersObj['txDroppedCaptureOverwrite'] = c.txDroppedCaptureOverwrite;
    countersObj['txDroppedCapacity'] = c.txDroppedCapacity;
    countersObj['txBudgetDropped'] = c.txBudgetDropped;
    countersObj['rxTrailersSeen'] = c.rxTrailersSeen;
    countersObj['rxMatched'] = c.rxMatched;
    countersObj['rxMissingTrailer'] = c.rxMissingTrailer;
    countersObj['rxMissingTx'] = c.rxMissingTx;
    countersObj['rxExpired'] = c.rxExpired;
    countersObj['recorderDropped'] = c.recorderDropped;
    root['counters'] = countersObj;

    const peersJson: Record<string, Object> = {};
    for (let i: number = 0; i < snapshot.peers.length; i++) {
      const peer: FrameTracePeerUi = snapshot.peers[i];
      if (!FrameTraceSnapshotParser.isSafeOpaqueSid(peer.participantSid)) {
        continue;
      }
      const pObj: Record<string, Object> = {};
      pObj['capKnown'] = peer.capKnown;
      pObj['ft'] = peer.ft;
      pObj['rx'] = peer.rx;
      pObj['clk'] = peer.clk;
      pObj['pres'] = peer.pres;
      pObj['clockState'] = peer.clockState;
      pObj['clockUncertaintyUs'] = peer.clockUncertaintyUs;
      pObj['acceptedClockSamples'] = peer.acceptedClockSamples;
      peersJson[peer.participantSid] = pObj;
    }
    root['peers'] = peersJson;

    const tracksJson: Record<string, Object> = {};
    for (let i: number = 0; i < snapshot.tracks.length; i++) {
      const track: FrameTraceTrackUi = snapshot.tracks[i];
      if (!FrameTraceSnapshotParser.isSafeOpaqueSid(track.trackSid)) {
        continue;
      }
      const tObj: Record<string, Object | null> = {};
      tObj['participantSid'] = FrameTraceSnapshotParser.isSafeOpaqueSid(track.participantSid)
        ? track.participantSid
        : '';
      tObj['tracked'] = track.tracked;
      tObj['trailerStripped'] = track.trailerStripped;
      tObj['rxTrailersMatched'] = track.rxTrailersMatched;
      tObj['completedCount'] = track.completedCount;

      const pc = track.presentationCounts;
      const pcObj: Record<string, Object> = {};
      pcObj['pending'] = pc.pending;
      pcObj['confirmed'] = pc.confirmed;
      pcObj['superseded'] = pc.superseded;
      pcObj['disjoint'] = pc.disjoint;
      pcObj['occluded'] = pc.occluded;
      pcObj['timeout'] = pc.timeout;
      pcObj['unsupported'] = pc.unsupported;
      pcObj['reset'] = pc.reset;
      tObj['presentationCounts'] = pcObj;

      const stagesJson: Record<string, Object> = {};
      for (let sIdx: number = 0; sIdx < FRAME_TRACE_STAGE_ORDER.length; sIdx++) {
        const key: string = FRAME_TRACE_STAGE_ORDER[sIdx];
        const st: FrameTraceStageUi = FrameTraceSnapshotParser.findStage(track, key) ?? {
          key: key,
          kind: FrameTraceSnapshotParser.defaultStageKind(key),
          n: 0,
          p50Us: null,
          p95Us: null,
          p99Us: null
        };
        const stObj: Record<string, Object | null> = {};
        stObj['kind'] = st.kind;
        stObj['n'] = st.n;
        stObj['p50Us'] = st.p50Us;
        stObj['p95Us'] = st.p95Us;
        stObj['p99Us'] = st.p99Us;
        stagesJson[key] = stObj;
      }
      tObj['stages'] = stagesJson;

      if (track.latestFrame !== null) {
        const lf: FrameTraceLatestFrameUi = track.latestFrame;
        const lfObj: Record<string, Object | null> = {};
        lfObj['frameId'] = lf.frameId;
        lfObj['clockState'] = lf.clockState;
        lfObj['clockUncertaintyUs'] = lf.clockUncertaintyUs;
        lfObj['e2eUncertaintyUs'] = lf.e2eUncertaintyUs;
        lfObj['networkUncertaintyUs'] = lf.networkUncertaintyUs;
        lfObj['presentationStatus'] = lf.presentationStatus;
        lfObj['presentationSource'] = lf.presentationSource;
        lfObj['presentId'] = lf.presentId;
        lfObj['rxPkts'] = lf.rxPkts;
        lfObj['txPkts'] = lf.txPkts;
        lfObj['e2eCaptureToSubmitUs'] = lf.e2eCaptureToSubmitUs;
        lfObj['e2eCaptureToDisplayUs'] = lf.e2eCaptureToDisplayUs;
        lfObj['submitToDisplayUs'] = lf.submitToDisplayUs;
        lfObj['networkOneWayUs'] = lf.networkOneWayUs;
        tObj['latestFrame'] = lfObj;
      } else {
        tObj['latestFrame'] = null;
      }

      tracksJson[track.trackSid] = tObj;
    }
    root['tracks'] = tracksJson;
    root['unavailableStages'] = snapshot.unavailableStages.slice(0);
    return root;
  }

  public static sanitizeRawJson(raw: string | null | undefined): Record<string, Object | null> | null {
    const parsed: FrameTraceSnapshotUi | null = FrameTraceSnapshotParser.parse(raw);
    if (parsed === null || !parsed.hasData) {
      return null;
    }
    return FrameTraceSnapshotParser.toSanitizedJson(parsed);
  }
}
