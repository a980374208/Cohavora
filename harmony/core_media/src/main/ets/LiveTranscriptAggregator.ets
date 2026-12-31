// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, CohavoraLogger, KernelNativeBridge } from 'core_kernel';
import { AppStrings, TranscriptSegment } from 'core_model';
import { JsonFieldReader } from 'core_network';

export type TranscriptListener = (segments: Array<TranscriptSegment>) => void;

const LOG_TAG: string = 'LiveTranscript';
const MAX_SEGMENTS: number = 400;
const PARTIAL_NOTIFY_THROTTLE_MS: number = 80;

// The native upsert key is (identity, segmentId). Frame the SID by length so
// a delimiter inside either field is harmless. Escape legacy IDs in the same
// namespace. Empty native IDs still ask the core to allocate a unique row.
function aggregationKey(segmentId: string, speakerSid?: string): string {
  const id = segmentId.trim();
  if (!id || (speakerSid === undefined && !id.startsWith('@'))) return id;
  return speakerSid === undefined ? '@-:' + id : '@' + speakerSid.length + ':' + speakerSid + id;
}

function externalSegmentId(key: string): string {
  if (!key.startsWith('@')) return key;
  if (key.startsWith('@-:')) return key.substring(3);
  const separator = key.indexOf(':');
  const length = Number(key.substring(1, separator));
  return separator > 1 && Number.isSafeInteger(length) && length >= 0 && separator + 1 + length < key.length
    ? key.substring(separator + 1 + length) : key;
}

/**
 * Aggregates live local & remote captions into an ordered transcript timeline
 * with in-place partial->final replacement and bilingual translation attachment.
 */
export class LiveTranscriptAggregator {
  private readonly nativeHandle: Object = BusinessNativeBridge.transcriptCreate(MAX_SEGMENTS);
  private listeners: Set<TranscriptListener> = new Set<TranscriptListener>();
  private seqCounter: number = 0;
  private cachedSegments: Array<TranscriptSegment> = [];
  private cacheDirty: boolean = true;
  private partialTimerId: number = -1;
  private lastNotifyMs: number = 0;
  private hasNotified: boolean = false;
  private pendingPartialNotify: boolean = false;
  private destroyed: boolean = false;

  public addListener(listener: TranscriptListener): void {
    this.listeners.add(listener);
    listener(this.getSegments());
  }

  public removeListener(listener: TranscriptListener): void {
    this.listeners.delete(listener);
  }

  public getSegments(): Array<TranscriptSegment> {
    if (!this.cacheDirty) {
      return this.cachedSegments.slice();
    }
    if (this.destroyed) {
      return [];
    }
    const rawJson: string = BusinessNativeBridge.transcriptEntriesJson(this.nativeHandle);
    const arr: Array<Object> = JsonFieldReader.parseArray(rawJson);
    const out: Array<TranscriptSegment> = [];
    for (let i: number = 0; i < arr.length; i++) {
      const rec = arr[i] as Record<string, Object>;
      if (rec === null || rec === undefined || typeof rec !== 'object') {
        continue;
      }
      const transText: string = JsonFieldReader.str(rec, 'translatedText');
      const isTrans: boolean = JsonFieldReader.bool(rec, 'isTranslated', false);
      const srcLang: string = JsonFieldReader.str(rec, 'sourceLanguage');
      const mainText: string = JsonFieldReader.str(rec, 'text');
      const startMs: number = JsonFieldReader.num(rec, 'timestampMs', 0);
      const endMs: number = JsonFieldReader.num(rec, 'endTimeMs', startMs);
      const key = JsonFieldReader.str(rec, 'segmentId');
      const seg: TranscriptSegment = {
        segmentId: externalSegmentId(key),
        aggregationKey: key,
        speakerIdentity: JsonFieldReader.str(rec, 'speakerIdentity'),
        speakerName: JsonFieldReader.str(rec, 'speakerName'),
        text: mainText,
        language: JsonFieldReader.str(rec, 'language'),
        isFinal: JsonFieldReader.bool(rec, 'isFinal', true),
        startTimeMs: startMs,
        endTimeMs: endMs,
        translatedText: transText.length > 0 ? transText : undefined,
        sourceText: isTrans && mainText.length > 0 ? mainText : undefined,
        sourceLanguage: srcLang.length > 0 ? srcLang : undefined,
        isTranslated: isTrans,
        isLocal: JsonFieldReader.bool(rec, 'isLocalSpeaker', false)
      };
      out.push(seg);
    }
    this.cachedSegments = out;
    this.cacheDirty = false;
    return this.cachedSegments.slice();
  }

  public pushLocalTranscript(
    roomHandle: number,
    speakerIdentity: string,
    speakerName: string,
    language: string,
    text: string,
    isFinal: boolean,
    publishToRoom: boolean
  ): void {
    if (this.destroyed) {
      return;
    }
    const clean: string = text.trim();
    if (clean.length === 0) {
      return;
    }
    const nowMs: number = Date.now();
    const existing: Array<TranscriptSegment> = this.getSegments();
    const lastIdx: number = existing.length - 1;
    let seqId: number = 0;
    let segmentId: string = '';
    let effectiveLang: string = language;
    if (
      lastIdx >= 0 &&
      !existing[lastIdx].isFinal &&
      existing[lastIdx].speakerIdentity === speakerIdentity &&
      existing[lastIdx].aggregationKey === aggregationKey(existing[lastIdx].segmentId)
    ) {
      seqId = this.seqCounter;
      segmentId = existing[lastIdx].segmentId;
      if (effectiveLang.length === 0) {
        effectiveLang = existing[lastIdx].language;
      }
    } else {
      this.seqCounter += 1;
      seqId = this.seqCounter;
      segmentId = `local_${this.seqCounter}`;
    }

    const effName: string = speakerName.length > 0 ? speakerName : speakerIdentity;
    BusinessNativeBridge.transcriptIngestNative(
      this.nativeHandle,
      speakerIdentity,
      aggregationKey(segmentId),
      clean,
      '',
      '',
      effectiveLang,
      '',
      nowMs,
      nowMs,
      isFinal,
      false,
      true,
      false,
      effName
    );
    this.cacheDirty = true;
    this.scheduleOrEmitListeners(!isFinal);

    if (publishToRoom && roomHandle > 0) {
      try {
        KernelNativeBridge.roomPublishAgentCaptionEx(roomHandle, {
          language: language,
          speakerIdentity: speakerIdentity,
          speakerName: speakerName,
          text: clean,
          isFinal: isFinal,
          seq: seqId,
          startTimeMs: nowMs,
          endTimeMs: nowMs
        });
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'publishAgentCaption', err as Object);
      }
    }
  }

  public pushRemoteSegment(segment: TranscriptSegment): void {
    this.ingestSegment(
      segment.speakerIdentity,
      segment.speakerName,
      segment.segmentId,
      segment.text,
      segment.sourceText ?? '',
      segment.language,
      segment.startTimeMs,
      segment.isFinal,
      segment.isTranslated === true,
      segment.isLocal === true
    );
  }

  public ingestSegment(
    speakerIdentity: string,
    speakerName: string,
    segmentId: string,
    text: string,
    sourceText: string,
    language: string,
    timestampMs: number,
    isFinal: boolean,
    isTranslated: boolean,
    isLocal: boolean,
    speakerSid?: string
  ): boolean {
    const cleanText: string = text.trim();
    if (cleanText.length === 0) {
      return false;
    }
    const effectiveSpeaker: string = speakerIdentity.length > 0 ? speakerIdentity : 'speaker';
    const effectiveName: string = speakerName.length > 0 ? speakerName : effectiveSpeaker;
    const effectiveSegId: string = speakerSid === undefined && segmentId.length === 0
      ? `seg_${effectiveSpeaker}_${timestampMs}`
      : aggregationKey(segmentId, speakerSid);
    const nowMs: number = timestampMs > 0 ? timestampMs : Date.now();
    if (this.destroyed) {
      return false;
    }
    const changed: boolean = BusinessNativeBridge.transcriptIngestNative(
      this.nativeHandle,
      effectiveSpeaker,
      effectiveSegId,
      cleanText,
      sourceText,
      '',
      language,
      '',
      nowMs,
      nowMs,
      isFinal,
      isTranslated,
      isLocal,
      false,
      effectiveName
    );
    if (changed) {
      this.cacheDirty = true;
      this.scheduleOrEmitListeners(!isFinal);
    }
    return changed;
  }

  public applyTranslation(
    speakerIdentity: string,
    segmentId: string,
    translatedText: string,
    targetLanguage: string,
    sourceText: string,
    speakerSid?: string
  ): boolean {
    if (this.destroyed) {
      return false;
    }
    const cleanTrans: string = translatedText.trim();
    if (cleanTrans.length === 0) {
      return false;
    }
    const cleanSource: string = sourceText.trim();
    const existing: Array<TranscriptSegment> = this.getSegments();
    const key = aggregationKey(segmentId, speakerSid);
    for (let i: number = existing.length - 1; i >= 0; i--) {
      const seg: TranscriptSegment = existing[i];
      if (
        seg.aggregationKey === key &&
        (speakerIdentity.length === 0 || seg.speakerIdentity === speakerIdentity)
      ) {
        const effSource: string = cleanSource.length > 0 ? cleanSource : seg.text;
        const effTargetLang: string = targetLanguage.length > 0 ? targetLanguage : seg.language;
        const effSrcLang: string = seg.sourceLanguage ?? seg.language;
        const changed: boolean = BusinessNativeBridge.transcriptIngestNative(
          this.nativeHandle,
          seg.speakerIdentity,
          key,
          cleanTrans,
          effSource,
          effSrcLang,
          effTargetLang,
          '',
          seg.startTimeMs,
          Date.now(),
          true,
          true,
          seg.isLocal === true,
          false,
          seg.speakerName
        );
        if (changed) {
          this.cacheDirty = true;
          this.scheduleOrEmitListeners(false);
        }
        return changed;
      }
    }
    return false;
  }

  public buildSummaryMarkdown(meetingTitle: string): string {
    const segs: Array<TranscriptSegment> = this.getSegments();
    const lines: Array<string> = [`# ${meetingTitle.length > 0 ? meetingTitle : 'Cohavora'}`, ''];
    if (segs.length === 0) {
      lines.push(AppStrings.get('minutes_no_transcripts'));
      return lines.join('\n');
    }
    for (let i: number = 0; i < segs.length; i++) {
      const s: TranscriptSegment = segs[i];
      lines.push(`- **${s.speakerName}**: ${s.text}`);
      if (s.translatedText !== undefined && s.translatedText.length > 0) {
        lines.push(`  - _${s.translatedText}_`);
      }
    }
    return lines.join('\n');
  }

  public clear(): void {
    if (this.destroyed) {
      return;
    }
    BusinessNativeBridge.transcriptClear(this.nativeHandle);
    this.cachedSegments = [];
    this.cacheDirty = false;
    this.scheduleOrEmitListeners(false);
  }

  public destroy(): void {
    if (this.destroyed) {
      return;
    }
    this.destroyed = true;
    this.cancelPartialTimer();
    this.pendingPartialNotify = false;
    this.listeners.clear();
    this.cachedSegments = [];
    this.cacheDirty = true;
    BusinessNativeBridge.transcriptDestroy(this.nativeHandle);
  }

  private cancelPartialTimer(): void {
    if (this.partialTimerId >= 0) {
      clearTimeout(this.partialTimerId);
      this.partialTimerId = -1;
    }
  }

  private scheduleOrEmitListeners(isPartial: boolean): void {
    if (this.destroyed) {
      return;
    }
    if (!isPartial) {
      this.cancelPartialTimer();
      this.pendingPartialNotify = false;
      this.notifyListeners();
      return;
    }
    const now: number = Date.now();
    const elapsed: number = this.hasNotified ? (now - this.lastNotifyMs) : PARTIAL_NOTIFY_THROTTLE_MS;
    if (elapsed >= PARTIAL_NOTIFY_THROTTLE_MS) {
      this.cancelPartialTimer();
      this.pendingPartialNotify = false;
      this.notifyListeners();
      return;
    }
    this.pendingPartialNotify = true;
    if (this.partialTimerId < 0) {
      const waitMs: number = Math.max(1, PARTIAL_NOTIFY_THROTTLE_MS - elapsed);
      this.partialTimerId = setTimeout((): void => {
        this.partialTimerId = -1;
        if (this.destroyed || !this.pendingPartialNotify) {
          return;
        }
        this.pendingPartialNotify = false;
        this.notifyListeners();
      }, waitMs);
    }
  }

  private notifyListeners(): void {
    if (this.destroyed) {
      return;
    }
    this.lastNotifyMs = Date.now();
    this.hasNotified = true;
    if (this.listeners.size === 0) {
      return;
    }
    const copy: Array<TranscriptSegment> = this.getSegments();
    this.listeners.forEach((cb: TranscriptListener) => {
      cb(copy);
    });
  }
}
