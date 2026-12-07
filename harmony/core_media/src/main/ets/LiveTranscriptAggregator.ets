// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, KernelNativeBridge } from 'core_kernel';
import { AppStrings, TranscriptSegment } from 'core_model';
import { JsonFieldReader } from 'core_network';

export type TranscriptListener = (segments: Array<TranscriptSegment>) => void;

const MAX_SEGMENTS: number = 400;

/**
 * Aggregates live local & remote captions into an ordered transcript timeline
 * with in-place partial->final replacement and bilingual translation attachment.
 */
export class LiveTranscriptAggregator {
  private readonly nativeHandle: Object = BusinessNativeBridge.transcriptCreate(MAX_SEGMENTS);
  private listeners: Set<TranscriptListener> = new Set<TranscriptListener>();
  private seqCounter: number = 0;

  public addListener(listener: TranscriptListener): void {
    this.listeners.add(listener);
    listener(this.getSegments());
  }

  public removeListener(listener: TranscriptListener): void {
    this.listeners.delete(listener);
  }

  public getSegments(): Array<TranscriptSegment> {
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
      const seg: TranscriptSegment = {
        segmentId: JsonFieldReader.str(rec, 'segmentId'),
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
    return out;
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
      existing[lastIdx].speakerIdentity === speakerIdentity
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
      segmentId,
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
    this.notifyListeners();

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
      } catch (_) {}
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
    isLocal: boolean
  ): boolean {
    const cleanText: string = text.trim();
    if (cleanText.length === 0) {
      return false;
    }
    const effectiveSpeaker: string = speakerIdentity.length > 0 ? speakerIdentity : 'speaker';
    const effectiveName: string = speakerName.length > 0 ? speakerName : effectiveSpeaker;
    const effectiveSegId: string = segmentId.length > 0
      ? segmentId
      : `seg_${effectiveSpeaker}_${timestampMs}`;
    const nowMs: number = timestampMs > 0 ? timestampMs : Date.now();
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
      this.notifyListeners();
    }
    return changed;
  }

  public applyTranslation(
    speakerIdentity: string,
    segmentId: string,
    translatedText: string,
    targetLanguage: string,
    sourceText: string
  ): boolean {
    const cleanTrans: string = translatedText.trim();
    if (cleanTrans.length === 0) {
      return false;
    }
    const cleanSource: string = sourceText.trim();
    const existing: Array<TranscriptSegment> = this.getSegments();
    for (let i: number = existing.length - 1; i >= 0; i--) {
      const seg: TranscriptSegment = existing[i];
      if (
        seg.segmentId === segmentId &&
        (speakerIdentity.length === 0 || seg.speakerIdentity === speakerIdentity)
      ) {
        const effSource: string = cleanSource.length > 0 ? cleanSource : seg.text;
        const effTargetLang: string = targetLanguage.length > 0 ? targetLanguage : seg.language;
        const effSrcLang: string = seg.sourceLanguage ?? seg.language;
        const changed: boolean = BusinessNativeBridge.transcriptIngestNative(
          this.nativeHandle,
          seg.speakerIdentity,
          seg.segmentId,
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
          this.notifyListeners();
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
    BusinessNativeBridge.transcriptClear(this.nativeHandle);
    this.notifyListeners();
  }

  public destroy(): void {
    BusinessNativeBridge.transcriptDestroy(this.nativeHandle);
  }

  private notifyListeners(): void {
    const copy: Array<TranscriptSegment> = this.getSegments();
    this.listeners.forEach((cb: TranscriptListener) => {
      cb(copy);
    });
  }
}
