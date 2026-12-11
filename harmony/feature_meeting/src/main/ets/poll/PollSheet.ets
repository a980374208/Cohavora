// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { deviceInfo } from '@kit.BasicServicesKit';
import { fileIo as fs, picker } from '@kit.CoreFileKit';
import { POLL_EXPORT_CSV, POLL_EXPORT_JSON } from 'core_kernel';
import { AppearanceMode, CohavoraLazyDataSource, buildRepeatVirtualScrollOptions } from 'core_model';
import {
  CohavoraComboBox,
  CohavoraComboOptionItem,
  CohavoraPalette,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import {
  PollCardDelegate,
  PollCardItem,
  createEmptyPollCardItem,
  samePollCardItem
} from '../mvd/PollCardDelegate';
import {
  DEFAULT_POLL_UI_STRINGS,
  PollOptionItem,
  PollUiStrings
} from '../mvd/PollOptionRowDelegate';

const MIN_POLL_OPTIONS: number = 2;
const MAX_POLL_OPTIONS: number = 10;
const MAX_TITLE_CHARS: number = 200;
const MAX_OPTION_CHARS: number = 100;

export interface PollCreateDraftSpec {
  title: string;
  options: Array<string>;
  choiceMode: number;
  minChoices: number;
  maxChoices: number;
  anonymous: boolean;
  allowChangeVote: boolean;
  visibility: number;
  durationSec: number;
  publishOnClose: boolean;
}

export interface PollDraftOptionItem {
  id: string;
  index: number;
  text: string;
}

/**
 * MVD delegate row for an editable option inside the Create Poll form.
 */
@ReusableV2
@ComponentV2
struct PollDraftOptionRowDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param optionId: string = '';
  @Param optionIndex: number = 0;
  @Param text: string = '';
  @Param canRemove: boolean = false;
  @Param strings: PollUiStrings = DEFAULT_POLL_UI_STRINGS;

  @Event onChangeText: (id: string, value: string) => void = (_id: string, _v: string) => {};
  @Event onRemove: (id: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      TextInput({
        text: this.text,
        placeholder: `${this.strings.optionPlaceholderPrefix}${this.optionIndex + 1}`
      })
        .layoutWeight(1)
        .height(36)
        .fontSize(13)
        .maxLength(MAX_OPTION_CHARS)
        .fontColor(this.palette().text)
        .placeholderColor(this.palette().textMuted)
        .backgroundColor(this.palette().surface)
        .borderRadius(10)
        .padding({ left: 10, right: 10 })
        .onChange((val: string) => {
          this.onChangeText(this.optionId, val);
        })

      if (this.canRemove) {
        Button(this.strings.removeOptionBtn)
          .height(32)
          .fontSize(11)
          .fontColor(this.palette().danger)
          .backgroundColor(this.palette().dangerSoft)
          .borderRadius(8)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.onRemove(this.optionId);
          })
      }
    }
    .width('100%')
    .alignItems(VerticalAlign.Center)
  }
}

/**
 * MVD virtualized Meeting Polls sheet supporting poll creation, voting, host management,
 * named voter detail inspection, and C++ safe JSON/CSV export via DocumentViewPicker + fileIo.
 */
@ComponentV2
export struct PollSheet {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param polls: Array<PollCardItem> = [];
  @Param localIsHost: boolean = false;
  @Param localIsAuthority: boolean = false;
  @Param busy: boolean = false;
  @Param statusBanner: string = '';
  @Param detailPollId: string = '';
  @Param detailOptionVoters: Array<Array<string>> = [];
  @Param detailLoading: boolean = false;
  @Param detailError: string = '';
  @Param detailHasMore: boolean = false;
  @Param detailLoaded: boolean = false;
  @Param strings: PollUiStrings = DEFAULT_POLL_UI_STRINGS;

  @Event onCreatePoll: (spec: PollCreateDraftSpec) => void = (_s: PollCreateDraftSpec) => {};
  @Event onSubmitVote: (pollId: string, optionIndices: Array<number>) => void =
    (_pid: string, _opts: Array<number>) => {};
  @Event onManageAction: (pollId: string, actionKind: number) => void =
    (_pid: string, _act: number) => {};
  @Event onRequestDetail: (pollId: string) => void = (_pid: string) => {};
  @Event onCloseDetail: () => void = () => {};
  @Event onGenerateExportSnapshot: (pollId: string, format: number) => string =
    (_pid: string, _fmt: number): string => '';
  @Event onExportResult: (ok: boolean, message: string) => void =
    (_ok: boolean, _msg: string) => {};
  @Event onClose: () => void = () => {};

  private readonly pollsDataSource: CohavoraLazyDataSource<PollCardItem> =
    new CohavoraLazyDataSource<PollCardItem>();

  private readonly pendingSelectionsMap: Map<string, Array<number>> = new Map<string, Array<number>>();
  private nextDraftOptionSeq: number = 3;

  @Local private pollsSnapshot: Array<PollCardItem> = [];
  @Local private createFormOpen: boolean = false;
  @Local private draftTitle: string = '';
  @Local private draftOptions: Array<PollDraftOptionItem> = [
    { id: 'opt_1', index: 0, text: '' },
    { id: 'opt_2', index: 1, text: '' }
  ];
  @Local private draftChoiceMode: number = 0;
  @Local private draftMinChoices: number = 1;
  @Local private draftMaxChoices: number = 2;
  @Local private draftAnonymous: boolean = false;
  @Local private draftAllowChange: boolean = false;
  @Local private draftVisibility: number = 0;
  @Local private draftDurationSec: number = 0;
  @Local private draftPublishOnClose: boolean = false;
  @Local private selectionVersion: number = 0;
  @Local private selectedDetailPollId: string = '';
  @Local private localNoticeText: string = '';

  private readonly durationPresets: Array<number> = [0, 60, 180, 300, 600];

  aboutToAppear(): void {
    this.syncPollsDataSource();
  }

  @Monitor('polls')
  onPollsChanged(): void {
    this.syncPollsDataSource();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private syncPollsDataSource(): void {
    this.pollsDataSource.updateItems(
      this.polls.slice().sort((a: PollCardItem, b: PollCardItem): number => {
        const rank: Array<number> = [0, 2, 1, 3, 4];
        const order: number = (rank[a.statusCode] ?? 5) - (rank[b.statusCode] ?? 5);
        return order !== 0 ? order : b.createdAtMs - a.createdAtMs;
      }),
      (p: PollCardItem) => p.pollId,
      samePollCardItem
    );
    this.pollsSnapshot = this.pollsDataSource.getAllSnapshot();
    if (this.selectedDetailPollId.length > 0 && !this.canShowDetail()) {
      this.closeDetail();
    }
  }

  private findPoll(pollId: string): PollCardItem | null {
    for (let i: number = 0; i < this.polls.length; i++) {
      if (this.polls[i].pollId === pollId) {
        return this.polls[i];
      }
    }
    return null;
  }

  private getPendingSelection(pollId: string): Array<number> {
    const _ver: number = this.selectionVersion;
    const found: Array<number> | undefined = this.pendingSelectionsMap.get(pollId);
    if (found !== undefined) {
      return found.slice();
    }
    return this.findPoll(pollId)?.myOptions.slice() ?? [];
  }

  private handleToggleOption(pollId: string, optionIndex: number): void {
    const poll: PollCardItem | null = this.findPoll(pollId);
    if (poll === null) {
      return;
    }
    if (poll.choiceMode === 0) {
      this.pendingSelectionsMap.set(pollId, [optionIndex]);
    } else {
      const hasExisting: boolean = this.pendingSelectionsMap.has(pollId);
      const current: Array<number> = hasExisting
        ? this.getPendingSelection(pollId)
        : poll.myOptions.slice();
      const pos: number = current.indexOf(optionIndex);
      if (pos >= 0) {
        current.splice(pos, 1);
      } else {
        const maxAllowed: number = Math.max(1, poll.maxChoices);
        if (current.length < maxAllowed) {
          current.push(optionIndex);
        }
      }
      current.sort((a: number, b: number) => a - b);
      this.pendingSelectionsMap.set(pollId, current);
    }
    this.selectionVersion += 1;
  }

  private addDraftOption(): void {
    if (this.draftOptions.length >= MAX_POLL_OPTIONS) {
      return;
    }
    const nextList: Array<PollDraftOptionItem> = [];
    for (let i: number = 0; i < this.draftOptions.length; i++) {
      nextList.push({
        id: this.draftOptions[i].id,
        index: i,
        text: this.draftOptions[i].text
      });
    }
    nextList.push({
      id: `opt_${this.nextDraftOptionSeq++}`,
      index: nextList.length,
      text: ''
    });
    this.draftOptions = nextList;
  }

  private updateDraftOptionText(id: string, value: string): void {
    for (let i: number = 0; i < this.draftOptions.length; i++) {
      if (this.draftOptions[i].id === id) {
        this.draftOptions[i] = {
          id: id,
          index: i,
          text: value
        };
        break;
      }
    }
  }

  private removeDraftOption(id: string): void {
    if (this.draftOptions.length <= MIN_POLL_OPTIONS) {
      return;
    }
    const filtered: Array<PollDraftOptionItem> = [];
    for (let i: number = 0; i < this.draftOptions.length; i++) {
      if (this.draftOptions[i].id !== id) {
        filtered.push({
          id: this.draftOptions[i].id,
          index: filtered.length,
          text: this.draftOptions[i].text
        });
      }
    }
    this.draftOptions = filtered;
    if (this.draftMaxChoices > filtered.length) {
      this.draftMaxChoices = filtered.length;
    }
    if (this.draftMinChoices > this.draftMaxChoices) {
      this.draftMinChoices = this.draftMaxChoices;
    }
  }

  private canSubmitCreateForm(): boolean {
    if (this.draftTitle.trim().length === 0 || this.busy) {
      return false;
    }
    let nonEmptyCount: number = 0;
    for (let i: number = 0; i < this.draftOptions.length; i++) {
      if (this.draftOptions[i].text.trim().length > 0) {
        nonEmptyCount += 1;
      }
    }
    return nonEmptyCount >= MIN_POLL_OPTIONS;
  }

  private submitCreateForm(): void {
    if (!this.canSubmitCreateForm()) {
      return;
    }
    const cleanedOpts: Array<string> = [];
    for (let i: number = 0; i < this.draftOptions.length; i++) {
      const t: string = this.draftOptions[i].text.trim();
      if (t.length > 0) {
        cleanedOpts.push(t);
      }
    }
    if (cleanedOpts.length < MIN_POLL_OPTIONS) {
      return;
    }
    const maxC: number =
      this.draftChoiceMode === 1 ? Math.min(cleanedOpts.length, Math.max(1, this.draftMaxChoices)) : 1;
    const minC: number =
      this.draftChoiceMode === 1 ? Math.min(maxC, Math.max(1, this.draftMinChoices)) : 1;
    const spec: PollCreateDraftSpec = {
      title: this.draftTitle.trim(),
      options: cleanedOpts,
      choiceMode: this.draftChoiceMode,
      minChoices: minC,
      maxChoices: maxC,
      anonymous: this.draftAnonymous,
      allowChangeVote: this.draftAllowChange,
      visibility: this.draftVisibility,
      durationSec: this.draftDurationSec,
      publishOnClose: this.draftPublishOnClose
    };
    this.onCreatePoll(spec);
    this.resetCreateForm();
    this.createFormOpen = false;
  }

  private resetCreateForm(): void {
    this.draftTitle = '';
    this.draftOptions = [
      { id: `opt_${this.nextDraftOptionSeq++}`, index: 0, text: '' },
      { id: `opt_${this.nextDraftOptionSeq++}`, index: 1, text: '' }
    ];
    this.draftChoiceMode = 0;
    this.draftMinChoices = 1;
    this.draftMaxChoices = 2;
    this.draftAnonymous = false;
    this.draftAllowChange = false;
    this.draftVisibility = 0;
    this.draftDurationSec = 0;
    this.draftPublishOnClose = false;
  }

  private async exportPollToFile(pollId: string, format: number): Promise<void> {
    const content: string = this.onGenerateExportSnapshot(pollId, format);
    if (content.length === 0) {
      this.localNoticeText = this.strings.exportEmptyError;
      this.onExportResult(false, this.strings.exportEmptyError);
      return;
    }
    const ext: string = format === POLL_EXPORT_CSV ? 'csv' : 'json';
    const fileName: string = `cohavora_${pollId}.${ext}`;
    try {
      const ctx: common.Context = this.getUIContext().getHostContext() as common.Context;
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(ctx);
      const saveOpts: picker.DocumentSaveOptions = new picker.DocumentSaveOptions();
      saveOpts.newFileNames = [fileName];
      if (deviceInfo.sdkApiVersion >= 23) {
        saveOpts.autoCreateEmptyFile = true;
      }
      const uris: Array<string> = await docPicker.save(saveOpts);
      if (uris.length === 0 || uris[0].length === 0) {
        this.localNoticeText = this.strings.exportFailedError;
        this.onExportResult(false, this.strings.exportFailedError);
        return;
      }
      const targetUri: string = uris[0];
      const file: fs.File = await fs.open(
        targetUri,
        fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC
      );
      try {
        const encoder: util.TextEncoder = new util.TextEncoder('utf-8');
        const encoded: Uint8Array = encoder.encodeInto(content);
        const ab: ArrayBuffer = new ArrayBuffer(encoded.byteLength);
        new Uint8Array(ab).set(encoded);
        await fs.write(file.fd, ab);
      } finally {
        await fs.close(file);
      }
      const okMsg: string = `${this.strings.exportSuccessPrefix}${fileName}`;
      this.localNoticeText = okMsg;
      this.onExportResult(true, okMsg);
    } catch (_) {
      this.localNoticeText = this.strings.exportFailedError;
      this.onExportResult(false, this.strings.exportFailedError);
    }
  }

  private visibilityLabels(): Array<string> {
    return [this.strings.visibilityLivePublic, this.strings.visibilityAfterVote,
      this.strings.visibilityHostUntilPublished];
  }

  private comboOption(value: number, label: string, selected: number): CohavoraComboOptionItem {
    return {
      id: String(value),
      title: label,
      subtitle: '',
      selected: value === selected,
      badgeText: '',
      badgeTone: StatusBadgeTone.NEUTRAL
    };
  }

  private choiceLimitOptions(minimum: number, maximum: number, selected: number): Array<CohavoraComboOptionItem> {
    const options: Array<CohavoraComboOptionItem> = [];
    for (let count: number = minimum; count <= maximum; count++) {
      options.push(this.comboOption(count, String(count), selected));
    }
    return options;
  }

  private formatDurationOption(sec: number): string {
    if (sec <= 0) {
      return this.strings.durationManualLabel;
    }
    return `${Math.round(sec / 60)}m`;
  }

  private activePollsCount(): number {
    let count: number = 0;
    for (let i: number = 0; i < this.polls.length; i++) {
      if (this.polls[i].statusCode === 0) {
        count += 1;
      }
    }
    return count;
  }

  private canShowDetail(): boolean {
    if (this.selectedDetailPollId.length === 0) return false;
    const poll: PollCardItem | null = this.findPoll(this.selectedDetailPollId);
    return poll !== null && !poll.anonymous && poll.countsVisible && poll.totalVoters > 0;
  }

  private closeDetail(): void {
    this.selectedDetailPollId = '';
    this.onCloseDetail();
  }

  @Builder
  private renderDetail(poll: PollCardItem) {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Button(this.strings.backToPollsBtn)
          .height(30)
          .fontSize(12)
          .fontColor(this.palette().accent)
          .backgroundColor(this.palette().accentSoft)
          .onClick(() => { this.closeDetail(); })
        Text(this.strings.viewVotersBtn)
          .layoutWeight(1)
          .fontSize(17)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
        Button(this.strings.closeBtn)
          .height(30)
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surfaceAlt)
          .onClick(() => { this.closeDetail(); this.onClose(); })
      }
      .width('100%')
      Text(poll.title)
        .width('100%')
        .fontSize(14)
        .fontColor(this.palette().text)
      if (this.detailLoaded && this.detailPollId === poll.pollId) {
        List({ space: 8 }) {
          Repeat<PollOptionItem>(poll.options)
            .each((item: RepeatItem<PollOptionItem>) => {
              ListItem() {
                Column({ space: 4 }) {
                  Text(item.item.text)
                    .fontSize(13)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.palette().text)
                  Text((this.detailOptionVoters[item.item.index] ?? []).join('、') || this.strings.noVotersLabel)
                    .fontSize(12)
                    .fontColor(this.palette().textSub)
                }
                .width('100%')
                .alignItems(HorizontalAlign.Start)
                .padding(10)
                .borderRadius(10)
                .backgroundColor(this.palette().surfaceAlt)
              }
            })
            .key((option: PollOptionItem): string => String(option.index))
        }
        .width('100%')
        .constraintSize({ maxHeight: 400 })
        .scrollBar(BarState.Auto)
      }
      if (this.detailError.length > 0) {
        Text(this.detailError)
          .fontSize(12)
          .fontColor(this.palette().danger)
      }
      if (this.detailLoading || this.detailPollId !== poll.pollId) {
        Text(this.strings.loadingVotersLabel)
          .fontSize(12)
          .fontColor(this.palette().textSub)
      } else if (this.detailHasMore || this.detailError.length > 0) {
        Button(this.detailError.length > 0 ? this.strings.retryDetailBtn : this.strings.loadMoreVotersBtn)
          .height(30)
          .fontSize(12)
          .fontColor(this.palette().accent)
          .backgroundColor(this.palette().accentSoft)
          .onClick(() => { this.onRequestDetail(poll.pollId); })
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
  }

  @Builder
  private renderPolls() {
      Row({ space: 8 }) {
        Text(this.strings.sheetTitle)
          .fontSize(17)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)

        if (this.activePollsCount() > 0) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: String(this.activePollsCount()),
            tone: StatusBadgeTone.ACCENT
          })
        }

        Blank()

        if (this.localIsAuthority && !this.createFormOpen) {
          Button(this.strings.newPollBtn)
            .height(30)
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(999)
            .padding({ left: 12, right: 12 })
            .onClick(() => {
              this.createFormOpen = true;
            })
        }

        Button(this.strings.closeBtn)
          .height(30)
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surfaceAlt)
          .borderRadius(999)
          .padding({ left: 12, right: 12 })
          .onClick(() => {
            this.onClose();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.statusBanner.length > 0 || this.localNoticeText.length > 0) {
        Text(this.localNoticeText.length > 0 ? this.localNoticeText : this.statusBanner)
          .fontSize(12)
          .fontColor(this.palette().accent)
          .backgroundColor(this.palette().accentSoft)
          .padding({ left: 10, right: 10, top: 6, bottom: 6 })
          .borderRadius(10)
          .width('100%')
      }

      if (this.createFormOpen && this.localIsAuthority) {
        Scroll() {
          Column({ space: 10 }) {
            Text(this.strings.createFormTitle)
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            TextInput({ text: this.draftTitle, placeholder: this.strings.questionPlaceholder })
              .width('100%')
              .height(38)
              .fontSize(13)
              .maxLength(MAX_TITLE_CHARS)
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .backgroundColor(this.palette().surface)
              .borderRadius(10)
              .padding({ left: 10, right: 10 })
              .onChange((val: string) => {
                this.draftTitle = val;
              })

            List({ space: 6 }) {
              Repeat<PollDraftOptionItem>(this.draftOptions)
                .each((ri: RepeatItem<PollDraftOptionItem>) => {
                  ListItem() {
                    PollDraftOptionRowDelegate({
                      themeMode: this.themeMode,
                      optionId: ri.item.id,
                      optionIndex: ri.item.index,
                      text: ri.item.text,
                      canRemove: this.draftOptions.length > MIN_POLL_OPTIONS,
                      strings: this.strings,
                      onChangeText: (id: string, val: string) => {
                        this.updateDraftOptionText(id, val);
                      },
                      onRemove: (id: string) => {
                        this.removeDraftOption(id);
                      }
                    })
                  }
                })
                .key((opt: PollDraftOptionItem) =>
                  `${opt.id}_${opt.index}_${this.draftOptions.length > MIN_POLL_OPTIONS ? 1 : 0}`
                )
                .virtualScroll(buildRepeatVirtualScrollOptions(this.draftOptions.length, true))
            }
            .width('100%')
            .constraintSize({ maxHeight: 168 })
            .cachedCount(6)

            if (this.draftOptions.length < MAX_POLL_OPTIONS) {
              Button(this.strings.addOptionBtn)
                .height(30)
                .fontSize(12)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().accentSoft)
                .borderRadius(8)
                .padding({ left: 10, right: 10 })
                .onClick(() => {
                  this.addDraftOption();
                })
            }

            Row({ space: 8 }) {
              Button(this.strings.choiceSingleLabel)
                .layoutWeight(1)
                .height(30)
                .fontSize(12)
                .fontColor(this.draftChoiceMode === 0 ? this.palette().onAccent : this.palette().text)
                .backgroundColor(this.draftChoiceMode === 0 ? this.palette().accent : this.palette().surface)
                .borderRadius(8)
                .onClick(() => {
                  this.draftChoiceMode = 0;
                })

              Button(this.strings.choiceMultiLabel)
                .layoutWeight(1)
                .height(30)
                .fontSize(12)
                .fontColor(this.draftChoiceMode === 1 ? this.palette().onAccent : this.palette().text)
                .backgroundColor(this.draftChoiceMode === 1 ? this.palette().accent : this.palette().surface)
                .borderRadius(8)
                .onClick(() => {
                  this.draftChoiceMode = 1;
                  if (this.draftMaxChoices < 2) {
                    this.draftMaxChoices = Math.min(this.draftOptions.length, 2);
                  }
                })
            }
            .width('100%')

            if (this.draftChoiceMode === 1) {
              Text(this.strings.minChoicesLabel)
                .fontSize(12)
                .fontColor(this.palette().textSub)
              CohavoraComboBox({
                themeMode: this.themeMode,
                selectedTitle: String(this.draftMinChoices),
                items: this.choiceLimitOptions(1, this.draftMaxChoices, this.draftMinChoices),
                onChoose: (id: string) => { this.draftMinChoices = Number(id); }
              })
              Text(this.strings.maxChoicesLabel)
                .fontSize(12)
                .fontColor(this.palette().textSub)
              CohavoraComboBox({
                themeMode: this.themeMode,
                selectedTitle: String(this.draftMaxChoices),
                items: this.choiceLimitOptions(this.draftMinChoices, this.draftOptions.length, this.draftMaxChoices),
                onChoose: (id: string) => { this.draftMaxChoices = Number(id); }
              })
            }

            Text(this.strings.visibilitySectionLabel)
              .fontSize(12)
              .fontColor(this.palette().textSub)
            CohavoraComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.visibilityLabels()[this.draftVisibility],
              items: this.visibilityLabels().map((label: string, index: number) =>
                this.comboOption(index, label, this.draftVisibility)),
              onChoose: (id: string) => { this.draftVisibility = Number(id); }
            })

            Text(this.strings.durationLabel)
              .fontSize(12)
              .fontColor(this.palette().textSub)
            CohavoraComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.formatDurationOption(this.draftDurationSec),
              items: this.durationPresets.map((sec: number) =>
                this.comboOption(sec, this.formatDurationOption(sec), this.draftDurationSec)),
              onChoose: (id: string) => { this.draftDurationSec = Number(id); }
            })

            Row({ space: 8 }) {
              Text(this.strings.anonymousToggleLabel)
                .fontSize(12)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.draftAnonymous })
                .onChange((isOn: boolean) => {
                  this.draftAnonymous = isOn;
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Row({ space: 8 }) {
              Text(this.strings.allowChangeToggleLabel)
                .fontSize(12)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.draftAllowChange })
                .onChange((isOn: boolean) => {
                  this.draftAllowChange = isOn;
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Row({ space: 8 }) {
              Text(this.strings.publishOnCloseToggleLabel)
                .fontSize(12)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.draftPublishOnClose })
                .onChange((isOn: boolean) => { this.draftPublishOnClose = isOn; })
            }
            .width('100%')

            Row({ space: 8 }) {
              Button(this.strings.cancelCreateBtn)
                .layoutWeight(1)
                .height(36)
                .fontSize(13)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surface)
                .borderRadius(10)
                .onClick(() => {
                  this.createFormOpen = false;
                })

              Button(this.strings.launchPollBtn)
                .layoutWeight(1)
                .height(36)
                .fontSize(13)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.canSubmitCreateForm() ? this.palette().accent : this.palette().textMuted)
                .borderRadius(10)
                .enabled(this.canSubmitCreateForm())
                .onClick(() => {
                  this.submitCreateForm();
                })
            }
            .width('100%')
          }
          .width('100%')
          .padding(12)
          .borderRadius(14)
          .backgroundColor(this.palette().surfaceAlt)
          .border({ width: 1, color: this.palette().border })
        }
        .width('100%')
        .align(Alignment.TopStart)
        .constraintSize({ maxHeight: 480 })
      } else if (this.pollsSnapshot.length === 0) {
        Column({ space: 6 }) {
          Text(this.strings.emptyTitle)
            .fontSize(14)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
          Text(this.strings.emptySubtitle)
            .fontSize(12)
            .fontColor(this.palette().textMuted)
            .textAlign(TextAlign.Center)
        }
        .width('100%')
        .justifyContent(FlexAlign.Center)
        .padding(20)
      } else {
        List({ space: 10 }) {
          Repeat<PollCardItem>(this.pollsSnapshot)
            .each((ri: RepeatItem<PollCardItem>) => {
              ListItem() {
                PollCardDelegate({
                  themeMode: this.themeMode,
                  poll: ri.item,
                  localIsAuthority: this.localIsAuthority,
                  pendingSelection: this.getPendingSelection(ri.item.pollId),
                  submitting: this.busy,
                  strings: this.strings,
                  onToggleOption: (pid: string, idx: number) => {
                    this.handleToggleOption(pid, idx);
                  },
                  onSubmitVote: (pid: string, opts: Array<number>) => {
                    this.onSubmitVote(pid, opts);
                  },
                  onManageAction: (pid: string, act: number) => {
                    this.onManageAction(pid, act);
                  },
                  onRequestDetail: (pid: string) => {
                    this.selectedDetailPollId = pid;
                    this.onRequestDetail(pid);
                  },
                  onExportPoll: (pid: string, fmt: number) => {
                    this.exportPollToFile(pid, fmt).catch(() => {});
                  }
                })
              }
            })
            .key((item: PollCardItem): string => item.pollId)
            .virtualScroll(buildRepeatVirtualScrollOptions(this.pollsSnapshot.length, true))
        }
        .width('100%')
        .constraintSize({ maxHeight: 440 })
        .cachedCount(4)
      }
  }

  build() {
    Column({ space: 12 }) {
      if (this.canShowDetail()) {
        this.renderDetail(this.findPoll(this.selectedDetailPollId) ?? createEmptyPollCardItem())
      } else {
        this.renderPolls()
      }
    }
    .width('100%')
    .padding(16)
    .backgroundColor(this.palette().surface)
  }
}
