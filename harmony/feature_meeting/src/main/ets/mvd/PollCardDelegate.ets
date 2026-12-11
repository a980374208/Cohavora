// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  POLL_ACTION_ARCHIVE,
  POLL_ACTION_CANCEL,
  POLL_ACTION_CLOSE,
  POLL_ACTION_PUBLISH,
  POLL_ACTION_UNPUBLISH,
  POLL_EXPORT_CSV,
  POLL_EXPORT_JSON
} from 'core_kernel';
import { AppearanceMode, AppLocale } from 'core_model';
import {
  CohavoraPalette,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import {
  DEFAULT_POLL_UI_STRINGS,
  PollOptionItem,
  PollOptionRowDelegate,
  PollUiStrings,
  samePollOptionRow
} from './PollOptionRowDelegate';

export interface PollCardItem {
  pollId: string;
  revision: number;
  title: string;
  status: string;
  statusCode: number;
  choiceMode: number;
  minChoices: number;
  maxChoices: number;
  anonymous: boolean;
  allowChangeVote: boolean;
  visibility: number;
  publishOnClose: boolean;
  createdAtMs: number;
  deadlineMs: number;
  creatorDisplayName: string;
  totalVoters: number;
  totalVotes: number;
  countsVisible: boolean;
  hasVoted: boolean;
  myOptions: Array<number>;
  options: Array<PollOptionItem>;
}

export function createEmptyPollCardItem(): PollCardItem {
  return {
    pollId: '',
    revision: 0,
    title: '',
    status: 'open',
    statusCode: 0,
    choiceMode: 0,
    minChoices: 1,
    maxChoices: 1,
    anonymous: false,
    allowChangeVote: false,
    visibility: 0,
    publishOnClose: false,
    createdAtMs: 0,
    deadlineMs: 0,
    creatorDisplayName: '',
    totalVoters: 0,
    totalVotes: 0,
    countsVisible: true,
    hasVoted: false,
    myOptions: [],
    options: []
  };
}

export function samePollCardItem(a: PollCardItem, b: PollCardItem): boolean {
  if (
    a.pollId !== b.pollId ||
    a.revision !== b.revision ||
    a.title !== b.title ||
    a.creatorDisplayName !== b.creatorDisplayName ||
    a.statusCode !== b.statusCode ||
    a.totalVoters !== b.totalVoters ||
    a.totalVotes !== b.totalVotes ||
    a.countsVisible !== b.countsVisible ||
    a.hasVoted !== b.hasVoted ||
    a.myOptions.length !== b.myOptions.length ||
    a.options.length !== b.options.length
  ) {
    return false;
  }
  for (let i: number = 0; i < a.myOptions.length; i++) {
    if (a.myOptions[i] !== b.myOptions[i]) {
      return false;
    }
  }
  for (let i: number = 0; i < a.options.length; i++) {
    if (!samePollOptionRow(a.options[i], b.options[i])) {
      return false;
    }
  }
  return true;
}

/**
 * MVD delegate card for a single room poll. Uses Repeat for options & detail breakdowns
 * and emits pure intent callbacks without duplicating business state machines.
 */
@ReusableV2
@ComponentV2
export struct PollCardDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param poll: PollCardItem = createEmptyPollCardItem();
  @Param localIsAuthority: boolean = false;
  @Param pendingSelection: Array<number> = [];
  @Param submitting: boolean = false;
  @Param strings: PollUiStrings = DEFAULT_POLL_UI_STRINGS;

  @Event onToggleOption: (pollId: string, optionIndex: number) => void =
    (_pid: string, _idx: number) => {};
  @Event onSubmitVote: (pollId: string, optionIndices: Array<number>) => void =
    (_pid: string, _opts: Array<number>) => {};
  @Event onManageAction: (pollId: string, actionKind: number) => void =
    (_pid: string, _act: number) => {};
  @Event onRequestDetail: (pollId: string) => void = (_pid: string) => {};
  @Event onExportPoll: (pollId: string, format: number) => void =
    (_pid: string, _fmt: number) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private statusLabel(): string {
    switch (this.poll.statusCode) {
      case 1:
        return this.strings.statusClosed;
      case 2:
        return this.strings.statusPublished;
      case 3:
        return this.strings.statusCancelled;
      case 4:
        return this.strings.statusArchived;
      default:
        return this.strings.statusOpen;
    }
  }

  private statusTone(): StatusBadgeTone {
    switch (this.poll.statusCode) {
      case 1:
        return StatusBadgeTone.WARNING;
      case 2:
        return StatusBadgeTone.SUCCESS;
      case 3:
        return StatusBadgeTone.DANGER;
      case 4:
        return StatusBadgeTone.NEUTRAL;
      default:
        return StatusBadgeTone.ACCENT;
    }
  }

  private visibilityLabel(): string {
    if (this.poll.visibility === 1) {
      return this.strings.visibilityAfterVote;
    }
    if (this.poll.visibility === 2) {
      return this.strings.visibilityHostUntilPublished;
    }
    return this.strings.visibilityLivePublic;
  }

  private canVote(): boolean {
    return this.poll.statusCode === 0 && (!this.poll.hasVoted || this.poll.allowChangeVote);
  }

  private effectiveSelection(): Array<number> {
    return this.canVote() ? this.pendingSelection : this.poll.myOptions;
  }

  private isOptionSelected(index: number): boolean {
    return this.effectiveSelection().indexOf(index) >= 0;
  }

  private isOptionMyVoted(index: number): boolean {
    return this.poll.myOptions.indexOf(index) >= 0;
  }

  private isSelectionValid(): boolean {
    const count: number = this.pendingSelection.length;
    if (this.poll.choiceMode === 0) {
      return count === 1;
    }
    const minC: number = Math.max(1, this.poll.minChoices);
    const maxC: number = Math.max(minC, this.poll.maxChoices);
    return count >= minC && count <= maxC;
  }

  build() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Text(this.poll.title)
          .fontSize(15)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: this.statusLabel(),
          tone: this.statusTone()
        })
      }
      .width('100%')
      .alignItems(VerticalAlign.Top)

      if (!this.poll.anonymous && this.poll.creatorDisplayName.length > 0) {
        Text(`${this.strings.creatorLabel}${this.poll.creatorDisplayName}`)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .width('100%')
      }

      Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
        Text(
          this.poll.choiceMode === 1
            ? `${this.strings.multipleChoiceBadge} (${this.poll.minChoices}-${this.poll.maxChoices})`
            : this.strings.singleChoiceBadge
        )
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surface)
          .padding({ left: 8, right: 8, top: 3, bottom: 3 })
          .borderRadius(8)
          .margin({ right: 6, bottom: 4 })

        Text(this.poll.anonymous ? this.strings.anonymousBadge : this.strings.namedBadge)
          .fontSize(11)
          .fontColor(this.poll.anonymous ? this.palette().accent : this.palette().textSub)
          .backgroundColor(this.poll.anonymous ? this.palette().accentSoft : this.palette().surface)
          .padding({ left: 8, right: 8, top: 3, bottom: 3 })
          .borderRadius(8)
          .margin({ right: 6, bottom: 4 })

        Text(this.visibilityLabel())
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surface)
          .padding({ left: 8, right: 8, top: 3, bottom: 3 })
          .borderRadius(8)
          .margin({ right: 6, bottom: 4 })

        Text(`${this.poll.totalVoters} ${this.strings.votersUnit}`)
          .fontSize(11)
          .fontColor(this.palette().textMuted)
          .padding({ left: 4, right: 4, top: 3, bottom: 3 })
          .margin({ right: 6, bottom: 4 })

        if (this.poll.deadlineMs > 0) {
          Text(`${this.strings.deadlinePrefix}${AppLocale.formatClockTime(this.poll.deadlineMs)}`)
            .fontSize(11)
            .fontColor(this.palette().textMuted)
            .padding({ left: 4, right: 4, top: 3, bottom: 3 })
            .margin({ bottom: 4 })
        }
      }
      .width('100%')

      Column({ space: 6 }) {
        Repeat<PollOptionItem>(this.poll.options)
          .each((ri: RepeatItem<PollOptionItem>) => {
            PollOptionRowDelegate({
              themeMode: this.themeMode,
              pollId: this.poll.pollId,
              optionIndex: ri.item.index,
              optionText: ri.item.text,
              voteCount: ri.item.count,
              percentage: ri.item.percentage,
              selected: this.isOptionSelected(ri.item.index),
              myVoted: this.isOptionMyVoted(ri.item.index),
              isMultiChoice: this.poll.choiceMode === 1,
              canSelect: this.canVote() && !this.submitting,
              countsVisible: this.poll.countsVisible,
              anonymous: this.poll.anonymous,
              sampleVoters: ri.item.voters,
              strings: this.strings,
              onToggleSelect: (pid: string, idx: number) => {
                this.onToggleOption(pid, idx);
              }
            })
          })
          .key((opt: PollOptionItem) => `${this.poll.pollId}_${opt.index}`)
      }
      .width('100%')

      if (!this.poll.countsVisible) {
        Text(this.strings.hiddenCountsHint)
          .fontSize(11)
          .fontColor(this.palette().textMuted)
          .width('100%')
      }

      if (this.canVote()) {
        Row({ space: 8 }) {
          Button(this.poll.hasVoted ? this.strings.updateVoteBtn : this.strings.submitVoteBtn)
            .layoutWeight(1)
            .height(34)
            .fontSize(13)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().onAccent)
            .backgroundColor(
              (this.isSelectionValid() && !this.submitting)
                ? this.palette().accent
                : this.palette().textMuted
            )
            .borderRadius(10)
            .enabled(this.isSelectionValid() && !this.submitting)
            .onClick(() => {
              this.onSubmitVote(this.poll.pollId, this.pendingSelection.slice());
            })
        }
        .width('100%')
      } else if (this.poll.hasVoted) {
        Row() {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.votedBadge,
            tone: StatusBadgeTone.SUCCESS
          })
        }
        .width('100%')
      }

      if (this.localIsAuthority && this.poll.statusCode !== 3 && this.poll.statusCode !== 4) {
        Row({ space: 6 }) {
          if (this.poll.statusCode === 0) {
            Button(this.strings.actionCloseBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().warning)
              .backgroundColor(this.palette().warningSoft)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_CLOSE);
              })

            Button(this.strings.actionCancelBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().danger)
              .backgroundColor(this.palette().dangerSoft)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_CANCEL);
              })
          } else if (this.poll.statusCode === 1) {
            Button(this.strings.actionPublishBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().onAccent)
              .backgroundColor(this.palette().accent)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_PUBLISH);
              })

            Button(this.strings.actionArchiveBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surface)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_ARCHIVE);
              })
          } else if (this.poll.statusCode === 2) {
            Button(this.strings.actionUnpublishBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().text)
              .backgroundColor(this.palette().surface)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_UNPUBLISH);
              })

            Button(this.strings.actionArchiveBtn)
              .height(28)
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surface)
              .borderRadius(8)
              .padding({ left: 10, right: 10 })
              .enabled(!this.submitting)
              .onClick(() => {
                this.onManageAction(this.poll.pollId, POLL_ACTION_ARCHIVE);
              })
          }
        }
        .width('100%')
      }

      Row({ space: 6 }) {
        if (!this.poll.anonymous && this.poll.countsVisible && this.poll.totalVoters > 0) {
          Button(this.strings.viewVotersBtn)
            .height(26)
            .fontSize(11)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .borderRadius(8)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onRequestDetail(this.poll.pollId);
            })
        }

        Blank()

        Button(this.strings.exportJsonBtn)
          .height(26)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surface)
          .border({ width: 1, color: this.palette().border })
          .borderRadius(8)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.onExportPoll(this.poll.pollId, POLL_EXPORT_JSON);
          })

        Button(this.strings.exportCsvBtn)
          .height(26)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surface)
          .border({ width: 1, color: this.palette().border })
          .borderRadius(8)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.onExportPoll(this.poll.pollId, POLL_EXPORT_CSV);
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(this.palette().surfaceAlt)
    .border({ width: 1, color: this.palette().border })
  }
}
