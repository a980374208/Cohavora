// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AiCaptionDisplayMode,
  AppearanceMode,
  AppLocale,
  TranscriptSegment
} from 'core_model';
import {
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import {
  AudioRouteEndpoint,
  AudioRouteKind
} from 'core_media';
import { MeetingStrings } from '../MeetingStrings';

@ReusableV2
@ComponentV2
export struct TranscriptSegmentDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param segmentId: string = '';
  @Param speakerName: string = '';
  @Param text: string = '';
  @Param translatedText: string = '';
  @Param sourceLanguage: string = '';
  @Param isFinal: boolean = true;
  @Param startTimeMs: number = 0;
  @Param captionDisplayMode: AiCaptionDisplayMode = AiCaptionDisplayMode.BILINGUAL;

  private primaryDisplayText(): string {
    const suffix: string = this.isFinal ? '' : '…';
    if (this.captionDisplayMode === AiCaptionDisplayMode.TRANSLATED_ONLY) {
      const trans: string = this.translatedText.trim();
      if (trans.length > 0) {
        return `${trans}${suffix}`;
      }
    }
    return `${this.text}${suffix}`;
  }

  private secondaryDisplayText(): string {
    if (this.captionDisplayMode !== AiCaptionDisplayMode.BILINGUAL) {
      return '';
    }
    const trans: string = this.translatedText.trim();
    if (trans.length === 0) {
      return '';
    }
    const suffix: string = this.isFinal ? '' : '…';
    return `${trans}${suffix}`;
  }

  build() {
    Column({ space: 6 }) {
      Row({ space: 8 }) {
        Text(this.speakerName)
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).accent)
        Text(AppLocale.formatClockTime(this.startTimeMs))
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).textMuted)
        Blank()
        if (!this.isFinal) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: 'LIVE',
            tone: StatusBadgeTone.WARNING
          })
        }
      }
      .width('100%')

      Text(this.primaryDisplayText())
        .fontSize(13)
        .fontColor(paletteForMode(this.themeMode).text)
        .width('100%')

      if (this.secondaryDisplayText().length > 0) {
        Text(this.secondaryDisplayText())
          .fontSize(12.5)
          .fontColor(paletteForMode(this.themeMode).accent)
          .width('100%')
      }
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }
}

@ReusableV2
@ComponentV2
export struct AudioRouteRowDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param kind: AudioRouteKind = AudioRouteKind.SPEAKER;
  @Param label: string = '';
  @Param selected: boolean = false;
  @Event onSelectRoute: (kind: AudioRouteKind) => void = (_k: AudioRouteKind) => {};

  build() {
    Row({ space: 10 }) {
      Text(this.label)
        .fontSize(14)
        .fontWeight(this.selected ? FontWeight.Bold : FontWeight.Normal)
        .fontColor(paletteForMode(this.themeMode).text)
        .layoutWeight(1)

      if (this.selected) {
        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: MeetingStrings.selectedRouteBadge(),
          tone: StatusBadgeTone.SUCCESS
        })
      }
    }
    .width('100%')
    .padding({ left: 14, right: 14, top: 12, bottom: 12 })
    .borderRadius(14)
    .backgroundColor(
      this.selected
        ? paletteForMode(this.themeMode).accentSoft
        : paletteForMode(this.themeMode).surfaceAlt
    )
    .border({
      width: 1,
      color: this.selected ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).border
    })
    .onClick(() => {
      this.onSelectRoute(this.kind);
    })
  }
}

export function transcriptRowKey(segment: TranscriptSegment): string {
  return `${segment.speakerIdentity.length}:${segment.speakerIdentity}${segment.aggregationKey ?? segment.segmentId}`;
}

export function sameTranscriptSegment(a: TranscriptSegment, b: TranscriptSegment): boolean {
  return transcriptRowKey(a) === transcriptRowKey(b) &&
    a.speakerName === b.speakerName &&
    a.segmentId === b.segmentId &&
    a.text === b.text &&
    a.isFinal === b.isFinal &&
    (a.translatedText ?? '') === (b.translatedText ?? '') &&
    (a.isTranslated === true) === (b.isTranslated === true);
}

export function sameAudioRouteEndpoint(a: AudioRouteEndpoint, b: AudioRouteEndpoint): boolean {
  return a.kind === b.kind && a.label === b.label && a.selected === b.selected;
}
