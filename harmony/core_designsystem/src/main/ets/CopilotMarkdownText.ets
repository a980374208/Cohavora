// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { LengthMetrics } from '@kit.ArkUI';
import { pasteboard } from '@kit.BasicServicesKit';
import { AppearanceMode, AppStrings } from 'core_model';
import { CohavoraPalette, CohavoraTheme, paletteForMode } from './CohavoraTheme';

enum MdBlockKind {
  HEADING = 'heading',
  BLOCK_QUOTE = 'blockquote',
  LIST_ITEM = 'list_item',
  CODE_BLOCK = 'code_block',
  PARAGRAPH = 'paragraph',
  DIVIDER = 'divider'
}

interface MdBlock {
  kind: MdBlockKind;
  level: number;
  marker: string;
  indentLevel: number;
  language: string;
  text: string;
  code: string;
}

enum MdInlineKind {
  TEXT = 'text',
  BOLD = 'bold',
  CODE = 'code',
  LINK = 'link'
}

interface MdInlineSegment {
  kind: MdInlineKind;
  text: string;
  bold: boolean;
}

function isHorizontalRuleLine(trimmedStart: string): boolean {
  if (trimmedStart.length < 3) {
    return false;
  }
  const clean: string = trimmedStart.trimEnd();
  if (clean.length < 3) {
    return false;
  }
  const marker: string = clean.charAt(0);
  if (marker !== '-' && marker !== '*' && marker !== '_') {
    return false;
  }
  for (let i: number = 0; i < clean.length; i++) {
    if (clean.charAt(i) !== marker) {
      return false;
    }
  }
  return true;
}

function parseHeadingLine(trimmedStart: string): MdBlock | null {
  let hashes: number = 0;
  while (hashes < trimmedStart.length && hashes < 4 && trimmedStart.charAt(hashes) === '#') {
    hashes += 1;
  }
  if (hashes === 0 || hashes >= trimmedStart.length) {
    return null;
  }
  const nextCh: string = trimmedStart.charAt(hashes);
  if (nextCh !== ' ' && nextCh !== '\t') {
    return null;
  }
  const body: string = trimmedStart.substring(hashes + 1).trim();
  if (body.length === 0) {
    return null;
  }
  return {
    kind: MdBlockKind.HEADING,
    level: hashes,
    marker: '',
    indentLevel: 0,
    language: '',
    text: body,
    code: ''
  };
}

function countLeadingSpaces(rawLine: string): number {
  let count: number = 0;
  while (count < rawLine.length) {
    const ch: string = rawLine.charAt(count);
    if (ch === ' ') {
      count += 1;
    } else if (ch === '\t') {
      count += 2;
    } else {
      break;
    }
  }
  return count;
}

function parseUnorderedListLine(rawLine: string): MdBlock | null {
  const leading: number = countLeadingSpaces(rawLine);
  const rest: string = rawLine.trimStart();
  if (rest.length < 2) {
    return null;
  }
  const ch: string = rest.charAt(0);
  if ((ch === '-' || ch === '*' || ch === '+') && (rest.charAt(1) === ' ' || rest.charAt(1) === '\t')) {
    const body: string = rest.substring(2).trimStart();
    if (body.length === 0) {
      return null;
    }
    return {
      kind: MdBlockKind.LIST_ITEM,
      level: 0,
      marker: '•',
      indentLevel: Math.min(3, Math.floor(leading / 2)),
      language: '',
      text: body,
      code: ''
    };
  }
  return null;
}

function parseOrderedListLine(rawLine: string): MdBlock | null {
  const leading: number = countLeadingSpaces(rawLine);
  const rest: string = rawLine.trimStart();
  let digits: number = 0;
  while (digits < rest.length) {
    const code: number = rest.charCodeAt(digits);
    if (code >= 48 && code <= 57) {
      digits += 1;
    } else {
      break;
    }
  }
  if (digits === 0 || digits + 1 >= rest.length) {
    return null;
  }
  if (rest.charAt(digits) !== '.') {
    return null;
  }
  const sep: string = rest.charAt(digits + 1);
  if (sep !== ' ' && sep !== '\t') {
    return null;
  }
  const body: string = rest.substring(digits + 2).trimStart();
  if (body.length === 0) {
    return null;
  }
  return {
    kind: MdBlockKind.LIST_ITEM,
    level: 0,
    marker: rest.substring(0, digits + 1),
    indentLevel: Math.min(3, Math.floor(leading / 2)),
    language: '',
    text: body,
    code: ''
  };
}

function isBlockStarter(rawLine: string, trimmedStart: string): boolean {
  if (trimmedStart.startsWith('```') || trimmedStart.startsWith('>')) {
    return true;
  }
  if (isHorizontalRuleLine(trimmedStart)) {
    return true;
  }
  if (parseHeadingLine(trimmedStart) !== null) {
    return true;
  }
  if (parseUnorderedListLine(rawLine) !== null) {
    return true;
  }
  return parseOrderedListLine(rawLine) !== null;
}

function isClosingFenceLine(candidateTrimmed: string, fenceLen: number): boolean {
  if (candidateTrimmed.length < fenceLen) {
    return false;
  }
  for (let i: number = 0; i < candidateTrimmed.length; i++) {
    if (candidateTrimmed.charAt(i) !== '`') {
      return false;
    }
  }
  return true;
}

function parseMarkdownBlocks(markdown: string): Array<MdBlock> {
  if (markdown.trim().length === 0) {
    return [];
  }
  const normalized: string = markdown.replace(/\r\n/g, '\n');
  const lines: Array<string> = normalized.split('\n');
  const blocks: Array<MdBlock> = [];
  let i: number = 0;

  while (i < lines.length) {
    const rawLine: string = lines[i];
    const trimmedStart: string = rawLine.trimStart();

    if (trimmedStart.length === 0) {
      i += 1;
      continue;
    }

    if (trimmedStart.startsWith('```')) {
      let fenceLen: number = 0;
      while (fenceLen < trimmedStart.length && trimmedStart.charAt(fenceLen) === '`') {
        fenceLen += 1;
      }
      const lang: string = trimmedStart.substring(fenceLen).trim();
      const codeLines: Array<string> = [];
      i += 1;
      while (i < lines.length) {
        const candidate: string = lines[i].trim();
        if (isClosingFenceLine(candidate, fenceLen)) {
          i += 1;
          break;
        }
        codeLines.push(lines[i]);
        i += 1;
      }
      blocks.push({
        kind: MdBlockKind.CODE_BLOCK,
        level: 0,
        marker: '',
        indentLevel: 0,
        language: lang,
        text: '',
        code: codeLines.join('\n')
      });
      continue;
    }

    if (isHorizontalRuleLine(trimmedStart)) {
      blocks.push({
        kind: MdBlockKind.DIVIDER,
        level: 0,
        marker: '',
        indentLevel: 0,
        language: '',
        text: '',
        code: ''
      });
      i += 1;
      continue;
    }

    const heading: MdBlock | null = parseHeadingLine(trimmedStart);
    if (heading !== null) {
      blocks.push(heading);
      i += 1;
      continue;
    }

    if (trimmedStart.startsWith('>')) {
      const quoteLines: Array<string> = [];
      while (i < lines.length) {
        const qTrimmed: string = lines[i].trimStart();
        if (!qTrimmed.startsWith('>')) {
          break;
        }
        const afterMarker: string = qTrimmed.substring(1);
        quoteLines.push(afterMarker.startsWith(' ') ? afterMarker.substring(1) : afterMarker);
        i += 1;
      }
      blocks.push({
        kind: MdBlockKind.BLOCK_QUOTE,
        level: 0,
        marker: '',
        indentLevel: 0,
        language: '',
        text: quoteLines.join('\n'),
        code: ''
      });
      continue;
    }

    const unordered: MdBlock | null = parseUnorderedListLine(rawLine);
    if (unordered !== null) {
      blocks.push(unordered);
      i += 1;
      continue;
    }

    const ordered: MdBlock | null = parseOrderedListLine(rawLine);
    if (ordered !== null) {
      blocks.push(ordered);
      i += 1;
      continue;
    }

    const paraLines: Array<string> = [];
    while (i < lines.length) {
      const cur: string = lines[i];
      const curTrimmed: string = cur.trimStart();
      if (curTrimmed.length === 0 || isBlockStarter(cur, curTrimmed)) {
        break;
      }
      paraLines.push(cur);
      i += 1;
    }
    if (paraLines.length > 0) {
      blocks.push({
        kind: MdBlockKind.PARAGRAPH,
        level: 0,
        marker: '',
        indentLevel: 0,
        language: '',
        text: paraLines.join('\n'),
        code: ''
      });
    } else {
      blocks.push({
        kind: MdBlockKind.PARAGRAPH,
        level: 0,
        marker: '',
        indentLevel: 0,
        language: '',
        text: rawLine,
        code: ''
      });
      i += 1;
    }
  }
  return blocks;
}

function findClosingMarkerOutsideCode(text: string, start: number, marker: string): number {
  let i: number = start;
  while (i <= text.length - marker.length) {
    if (text.charAt(i) === '`') {
      const closeTick: number = text.indexOf('`', i + 1);
      if (closeTick > i) {
        i = closeTick + 1;
        continue;
      }
    }
    if (text.startsWith(marker, i)) {
      return i;
    }
    i += 1;
  }
  return -1;
}

function appendInlineSegments(
  text: string,
  inheritedBold: boolean,
  out: Array<MdInlineSegment>
): void {
  let i: number = 0;
  let plainBuf: string = '';

  const flushPlain = (): void => {
    if (plainBuf.length > 0) {
      out.push({
        kind: inheritedBold ? MdInlineKind.BOLD : MdInlineKind.TEXT,
        text: plainBuf,
        bold: inheritedBold
      });
      plainBuf = '';
    }
  };

  while (i < text.length) {
    const ch: string = text.charAt(i);

    if (ch === '`') {
      const tickCount: number = (i + 1 < text.length && text.charAt(i + 1) === '`') ? 2 : 1;
      const marker: string = tickCount === 2 ? '``' : '`';
      const end: number = text.indexOf(marker, i + tickCount);
      if (end > i + tickCount) {
        flushPlain();
        out.push({
          kind: MdInlineKind.CODE,
          text: text.substring(i + tickCount, end),
          bold: inheritedBold
        });
        i = end + tickCount;
        continue;
      }
      plainBuf += marker;
      i += tickCount;
      continue;
    }

    if (
      i + 1 < text.length &&
      ((ch === '*' && text.charAt(i + 1) === '*') || (ch === '_' && text.charAt(i + 1) === '_'))
    ) {
      const marker: string = text.substring(i, i + 2);
      const end: number = findClosingMarkerOutsideCode(text, i + 2, marker);
      if (end > i + 2) {
        flushPlain();
        appendInlineSegments(text.substring(i + 2, end), true, out);
        i = end + 2;
        continue;
      }
      plainBuf += marker;
      i += 2;
      continue;
    }

    if (ch === '[') {
      const labelEnd: number = text.indexOf('](', i + 1);
      const urlEnd: number = labelEnd > i + 1 ? text.indexOf(')', labelEnd + 2) : -1;
      if (labelEnd > i + 1 && urlEnd > labelEnd + 2) {
        const label: string = text.substring(i + 1, labelEnd);
        const url: string = text.substring(labelEnd + 2, urlEnd);
        if (!label.includes('\n') && !url.includes('\n') && !url.includes(' ')) {
          flushPlain();
          out.push({
            kind: MdInlineKind.LINK,
            text: label,
            bold: inheritedBold
          });
          i = urlEnd + 1;
          continue;
        }
      }
    }

    plainBuf += ch;
    i += 1;
  }
  flushPlain();
}

function buildStyledMarkdownString(
  text: string,
  palette: CohavoraPalette,
  textColor: string,
  baseFontSize: number,
  isBold: boolean
): MutableStyledString {
  const segments: Array<MdInlineSegment> = [];
  appendInlineSegments(text, isBold, segments);

  let fullPlain: string = '';
  const styleOptions: Array<StyleOptions> = [];
  const codeBg: string = palette.isDark ? '#FF283244' : palette.surfaceAlt;
  const codeFg: string = palette.isDark ? palette.accent : palette.accent2;
  const codeSizeFp: number = Math.max(10, baseFontSize * 0.92);

  for (let i: number = 0; i < segments.length; i++) {
    const seg: MdInlineSegment = segments[i];
    if (seg.text.length === 0) {
      continue;
    }
    const start: number = fullPlain.length;
    const len: number = seg.text.length;
    fullPlain += seg.text;

    if (seg.kind === MdInlineKind.CODE) {
      styleOptions.push({
        start: start,
        length: len,
        styledKey: StyledStringKey.FONT,
        styledValue: new TextStyle({
          fontColor: codeFg,
          fontSize: LengthMetrics.fp(codeSizeFp),
          fontWeight: FontWeight.Medium,
          fontFamily: 'monospace'
        })
      });
      styleOptions.push({
        start: start,
        length: len,
        styledKey: StyledStringKey.BACKGROUND_COLOR,
        styledValue: new BackgroundColorStyle({
          color: codeBg,
          radius: 4
        })
      });
    } else if (seg.kind === MdInlineKind.LINK) {
      styleOptions.push({
        start: start,
        length: len,
        styledKey: StyledStringKey.FONT,
        styledValue: new TextStyle({
          fontColor: palette.accent,
          fontSize: LengthMetrics.fp(baseFontSize),
          fontWeight: FontWeight.Medium
        })
      });
      styleOptions.push({
        start: start,
        length: len,
        styledKey: StyledStringKey.DECORATION,
        styledValue: new DecorationStyle({
          type: TextDecorationType.Underline,
          color: palette.accent
        })
      });
    } else {
      styleOptions.push({
        start: start,
        length: len,
        styledKey: StyledStringKey.FONT,
        styledValue: new TextStyle({
          fontColor: textColor,
          fontSize: LengthMetrics.fp(baseFontSize),
          fontWeight: seg.bold ? FontWeight.Bold : FontWeight.Normal
        })
      });
    }
  }

  if (fullPlain.length === 0) {
    return new MutableStyledString(' ');
  }
  return new MutableStyledString(fullPlain, styleOptions);
}

@ComponentV2
struct MarkdownStyledText {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param text: string = '';
  @Param textColor: string = '#FF13241F';
  @Param baseFontSize: number = 13;
  @Param baseLineHeight: number = 19;
  @Param isBold: boolean = false;

  private readonly textController: TextController = new TextController();
  private textAttached: boolean = false;

  @Monitor('themeMode', 'text', 'textColor', 'baseFontSize', 'baseLineHeight', 'isBold')
  onStyledPropsChanged(): void {
    if (this.textAttached) {
      this.applyStyledText();
    }
  }

  private applyStyledText(): void {
    try {
      const palette: CohavoraPalette = paletteForMode(this.themeMode);
      const styled: MutableStyledString = buildStyledMarkdownString(
        this.text,
        palette,
        this.textColor,
        this.baseFontSize,
        this.isBold
      );
      this.textController.setStyledString(styled);
    } catch (_) {
    }
  }

  build() {
    Text(undefined, { controller: this.textController })
      .width('100%')
      .fontSize(this.baseFontSize)
      .lineHeight(this.baseLineHeight)
      .fontColor(this.textColor)
      .copyOption(CopyOptions.LocalDevice)
      .onAppear(() => {
        this.textAttached = true;
        this.applyStyledText();
      })
  }
}

@ComponentV2
struct MarkdownCodeBlockCard {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param language: string = '';
  @Param code: string = '';

  @Local private copied: boolean = false;
  private copyTimerId: number = -1;

  aboutToDisappear(): void {
    this.clearCopyTimer();
  }

  @Monitor('code')
  onCodeChanged(): void {
    this.clearCopyTimer();
    this.copied = false;
  }

  private clearCopyTimer(): void {
    if (this.copyTimerId >= 0) {
      clearTimeout(this.copyTimerId);
      this.copyTimerId = -1;
    }
  }

  private handleCopyCode(): void {
    try {
      const data: pasteboard.PasteData = pasteboard.createData(
        pasteboard.MIMETYPE_TEXT_PLAIN,
        this.code
      );
      pasteboard.getSystemPasteboard().setData(data).catch(() => {});
    } catch (_) {
    }
    this.clearCopyTimer();
    this.copied = true;
    this.copyTimerId = setTimeout(() => {
      this.copyTimerId = -1;
      this.copied = false;
    }, 1800);
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private langBadgeLabel(): string {
    const clean: string = this.language.trim();
    if (clean.length > 0) {
      return clean;
    }
    return AppStrings.getForLang('copilot_code_badge', this.appLangCode);
  }

  private copyButtonLabel(): string {
    if (this.copied) {
      return AppStrings.getForLang('copilot_copied_btn', this.appLangCode);
    }
    return AppStrings.getForLang('copilot_copy_btn', this.appLangCode);
  }

  private isDarkTheme(): boolean {
    return this.palette().isDark;
  }

  build() {
    Column({ space: 0 }) {
      Row({ space: 8 }) {
        Text(this.langBadgeLabel())
          .fontSize(10.5)
          .fontWeight(FontWeight.Bold)
          .fontFamily('monospace')
          .fontColor(this.isDarkTheme() ? '#FF58B4FF' : this.palette().accent)
          .padding({ left: 8, right: 8, top: 3, bottom: 3 })
          .borderRadius(6)
          .backgroundColor(this.isDarkTheme() ? '#2658B4FF' : this.palette().accentSoft)
          .maxLines(1)

        Blank()

        Button(this.copyButtonLabel())
          .height(26)
          .borderRadius(8)
          .padding({ left: 10, right: 10 })
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.copied
              ? this.palette().success
              : (this.isDarkTheme() ? '#FFE6EDF3' : this.palette().accent)
          )
          .backgroundColor(
            this.copied
              ? this.palette().successSoft
              : (this.isDarkTheme() ? '#1FFFFFFF' : this.palette().surface)
          )
          .border({
            width: this.isDarkTheme() ? 0 : 1,
            color: this.copied ? this.palette().success : this.palette().border
          })
          .onClick(() => {
            this.handleCopyCode();
          })
      }
      .width('100%')
      .padding({ left: 10, right: 10, top: 7, bottom: 7 })
      .backgroundColor(this.isDarkTheme() ? '#FF121A26' : '#FFE7EEF5')

      Divider()
        .color(this.isDarkTheme() ? '#24FFFFFF' : this.palette().border)

      Scroll() {
        Text(this.code)
          .fontSize(12)
          .lineHeight(17.5)
          .fontFamily('monospace')
          .fontColor(this.isDarkTheme() ? '#FFE6EDF3' : '#FF1B2733')
          .copyOption(CopyOptions.LocalDevice)
      }
      .scrollable(ScrollDirection.Horizontal)
      .scrollBar(BarState.Auto)
      .width('100%')
      .padding({ left: 12, right: 12, top: 10, bottom: 10 })
      .align(Alignment.TopStart)
    }
    .width('100%')
    .borderRadius(12)
    .clip(true)
    .backgroundColor(this.isDarkTheme() ? '#FF0B1017' : '#FFF3F6FA')
    .border({ width: 1, color: this.isDarkTheme() ? '#26FFFFFF' : this.palette().border })
  }
}

/**
 * Streaming-friendly lightweight Markdown renderer designed for @ReusableV2 ArkUI V2 message delegates.
 * Renders headings, blockquotes, ordered/unordered lists, dividers, inline code/bold/links via
 * TextController + MutableStyledString (zero nested child node bloat), and copyable fenced code blocks.
 */
@ComponentV2
export struct CopilotMarkdownText {
  @Param themeMode: AppearanceMode = CohavoraTheme.getAppearanceMode();
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param markdown: string = '';
  @Param textColor: string = '';
  @Param baseFontSize: number = 13;
  @Param baseLineHeight: number = 19;

  @Local private blocks: Array<MdBlock> = [];

  aboutToAppear(): void {
    this.blocks = parseMarkdownBlocks(this.markdown);
  }

  @Monitor('markdown')
  onMarkdownChanged(): void {
    this.blocks = parseMarkdownBlocks(this.markdown);
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private resolvedTextColor(): string {
    return this.textColor.length > 0 ? this.textColor : this.palette().text;
  }

  private headingFontSize(level: number): number {
    if (level === 1) {
      return this.baseFontSize + 4;
    }
    if (level === 2) {
      return this.baseFontSize + 2.5;
    }
    if (level === 3) {
      return this.baseFontSize + 1;
    }
    return this.baseFontSize;
  }

  build() {
    if (this.blocks.length > 0) {
      Column({ space: 6 }) {
        Repeat<MdBlock>(this.blocks)
          .each((ri: RepeatItem<MdBlock>) => {
            if (ri.item.kind === MdBlockKind.HEADING) {
              MarkdownStyledText({
                themeMode: this.themeMode,
                text: ri.item.text,
                textColor: this.resolvedTextColor(),
                baseFontSize: this.headingFontSize(ri.item.level),
                baseLineHeight: this.headingFontSize(ri.item.level) + 5,
                isBold: true
              })
            } else if (ri.item.kind === MdBlockKind.BLOCK_QUOTE) {
              Column() {
                MarkdownStyledText({
                  themeMode: this.themeMode,
                  text: ri.item.text,
                  textColor: this.palette().textSub,
                  baseFontSize: this.baseFontSize,
                  baseLineHeight: this.baseLineHeight,
                  isBold: false
                })
              }
              .width('100%')
              .padding({ left: 10, right: 10, top: 7, bottom: 7 })
              .borderRadius({ topLeft: 4, bottomLeft: 4, topRight: 8, bottomRight: 8 })
              .backgroundColor(this.palette().surface)
              .border({
                width: { left: 3.5 },
                color: this.palette().accent
              })
            } else if (ri.item.kind === MdBlockKind.LIST_ITEM) {
              Row({ space: 6 }) {
                Text(ri.item.marker)
                  .fontSize(this.baseFontSize)
                  .lineHeight(this.baseLineHeight)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().accent)
                Column() {
                  MarkdownStyledText({
                    themeMode: this.themeMode,
                    text: ri.item.text,
                    textColor: this.resolvedTextColor(),
                    baseFontSize: this.baseFontSize,
                    baseLineHeight: this.baseLineHeight,
                    isBold: false
                  })
                }
                .layoutWeight(1)
              }
              .width('100%')
              .alignItems(VerticalAlign.Top)
              .padding({ left: ri.item.indentLevel * 12 })
            } else if (ri.item.kind === MdBlockKind.CODE_BLOCK) {
              MarkdownCodeBlockCard({
                themeMode: this.themeMode,
                appLangCode: this.appLangCode,
                language: ri.item.language,
                code: ri.item.code
              })
            } else if (ri.item.kind === MdBlockKind.DIVIDER) {
              Divider()
                .color(this.palette().border)
                .margin({ top: 2, bottom: 2 })
            } else {
              MarkdownStyledText({
                themeMode: this.themeMode,
                text: ri.item.text,
                textColor: this.resolvedTextColor(),
                baseFontSize: this.baseFontSize,
                baseLineHeight: this.baseLineHeight,
                isBold: false
              })
            }
          })
          .key((block: MdBlock, idx: number) =>
            `${idx}_${block.kind}_${block.level}_${block.indentLevel}_${block.language}`
          )
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)
    }
  }
}
