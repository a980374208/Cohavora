// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode } from 'core_model';
import { CohavoraPalette, paletteForMode } from 'core_designsystem';

export interface PollOptionItem {
  index: number;
  text: string;
  count: number;
  percentage: number;
  voters: Array<string>;
}

export interface PollUiStrings {
  sheetTitle: string;
  newPollBtn: string;
  closeBtn: string;
  emptyTitle: string;
  emptySubtitle: string;
  statusOpen: string;
  statusClosed: string;
  statusPublished: string;
  statusCancelled: string;
  statusArchived: string;
  singleChoiceBadge: string;
  multipleChoiceBadge: string;
  anonymousBadge: string;
  namedBadge: string;
  visibilityLivePublic: string;
  visibilityAfterVote: string;
  visibilityHostUntilPublished: string;
  votesUnit: string;
  votersUnit: string;
  creatorLabel: string;
  hiddenCountsHint: string;
  myVoteBadge: string;
  submitVoteBtn: string;
  updateVoteBtn: string;
  votedBadge: string;
  actionCloseBtn: string;
  actionPublishBtn: string;
  actionUnpublishBtn: string;
  actionCancelBtn: string;
  actionArchiveBtn: string;
  viewVotersBtn: string;
  backToPollsBtn: string;
  retryDetailBtn: string;
  loadMoreVotersBtn: string;
  loadingVotersLabel: string;
  noVotersLabel: string;
  exportJsonBtn: string;
  exportCsvBtn: string;
  exportSuccessPrefix: string;
  exportEmptyError: string;
  exportFailedError: string;
  createFormTitle: string;
  questionPlaceholder: string;
  optionPlaceholderPrefix: string;
  addOptionBtn: string;
  removeOptionBtn: string;
  choiceSingleLabel: string;
  choiceMultiLabel: string;
  minChoicesLabel: string;
  maxChoicesLabel: string;
  anonymousToggleLabel: string;
  allowChangeToggleLabel: string;
  publishOnCloseToggleLabel: string;
  durationLabel: string;
  durationManualLabel: string;
  visibilitySectionLabel: string;
  launchPollBtn: string;
  cancelCreateBtn: string;
  deadlinePrefix: string;
}

export const DEFAULT_POLL_UI_STRINGS: PollUiStrings = {
  sheetTitle: '会议投票',
  newPollBtn: '+ 发起投票',
  closeBtn: '关闭',
  emptyTitle: '暂无会议投票',
  emptySubtitle: '主持人或联席主持人发起投票后，参会人可在此实时参与',
  statusOpen: '进行中',
  statusClosed: '已截止',
  statusPublished: '已公示',
  statusCancelled: '已作废',
  statusArchived: '已归档',
  singleChoiceBadge: '单选',
  multipleChoiceBadge: '多选',
  anonymousBadge: '匿名',
  namedBadge: '实名',
  visibilityLivePublic: '实时公开',
  visibilityAfterVote: '投票后可见',
  visibilityHostUntilPublished: '公示前仅主持人可见',
  votesUnit: '票',
  votersUnit: '人参与',
  creatorLabel: '发起人：',
  hiddenCountsHint: '票数暂不公开，待满足条件后展示',
  myVoteBadge: '已选',
  submitVoteBtn: '提交投票',
  updateVoteBtn: '修改投票',
  votedBadge: '已投票',
  actionCloseBtn: '结束投票',
  actionPublishBtn: '公布结果',
  actionUnpublishBtn: '停止公示',
  actionCancelBtn: '作废',
  actionArchiveBtn: '归档',
  viewVotersBtn: '实名明细',
  backToPollsBtn: '返回投票',
  retryDetailBtn: '重试',
  loadMoreVotersBtn: '加载更多投票人',
  loadingVotersLabel: '正在同步实名投票明细...',
  noVotersLabel: '暂无投票人',
  exportJsonBtn: '导出 JSON',
  exportCsvBtn: '导出 CSV',
  exportSuccessPrefix: '已导出：',
  exportEmptyError: '暂无可导出的投票快照内容',
  exportFailedError: '文件保存取消或失败',
  createFormTitle: '发起会议投票',
  questionPlaceholder: '输入投票主题（1~200 字）',
  optionPlaceholderPrefix: '选项 ',
  addOptionBtn: '+ 添加选项',
  removeOptionBtn: '移除',
  choiceSingleLabel: '单选',
  choiceMultiLabel: '多选',
  minChoicesLabel: '最少选择项数',
  maxChoicesLabel: '最多选择项数',
  anonymousToggleLabel: '匿名投票（严格隔离身份）',
  allowChangeToggleLabel: '截止前允许改票',
  publishOnCloseToggleLabel: '截止后自动公示',
  durationLabel: '投票时限',
  durationManualLabel: '手动截止',
  visibilitySectionLabel: '结果可见性',
  launchPollBtn: '立即发布',
  cancelCreateBtn: '取消',
  deadlinePrefix: '截止时间：'
};

export function samePollOptionRow(a: PollOptionItem, b: PollOptionItem): boolean {
  if (
    a.index !== b.index ||
    a.text !== b.text ||
    a.count !== b.count ||
    Math.abs(a.percentage - b.percentage) >= 0.05 ||
    a.voters.length !== b.voters.length
  ) {
    return false;
  }
  for (let i: number = 0; i < a.voters.length; i++) {
    if (a.voters[i] !== b.voters[i]) {
      return false;
    }
  }
  return true;
}

/**
 * Stateless MVD row delegate for a single poll option inside PollCardDelegate.
 */
@ReusableV2
@ComponentV2
export struct PollOptionRowDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param pollId: string = '';
  @Param optionIndex: number = 0;
  @Param optionText: string = '';
  @Param voteCount: number = 0;
  @Param percentage: number = 0;
  @Param selected: boolean = false;
  @Param myVoted: boolean = false;
  @Param isMultiChoice: boolean = false;
  @Param canSelect: boolean = false;
  @Param countsVisible: boolean = true;
  @Param anonymous: boolean = false;
  @Param sampleVoters: Array<string> = [];
  @Param strings: PollUiStrings = DEFAULT_POLL_UI_STRINGS;

  @Event onToggleSelect: (pollId: string, optionIndex: number) => void =
    (_pid: string, _idx: number) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private clampedPercent(): number {
    if (!this.countsVisible || this.percentage <= 0) {
      return 0;
    }
    return Math.min(100, Math.max(0, this.percentage));
  }

  private progressColor(): string {
    if (this.clampedPercent() === 0) {
      return this.palette().surface;
    }
    return (this.selected || this.myVoted) ? this.palette().accentSoft : this.palette().surfaceTonal;
  }

  private sampleVotersLine(): string {
    if (this.anonymous || !this.countsVisible || this.sampleVoters.length === 0) {
      return '';
    }
    return this.sampleVoters.join('、');
  }

  build() {
    Column({ space: 4 }) {
      Row({ space: 8 }) {
        Stack({ alignContent: Alignment.Center }) {
          if (this.isMultiChoice) {
            Column()
              .width(18)
              .height(18)
              .borderRadius(5)
              .backgroundColor(
                this.selected ? this.palette().accent : Color.Transparent
              )
              .border({
                width: 1.5,
                color: this.selected ? this.palette().accent : this.palette().textMuted
              })
          } else {
            Column()
              .width(18)
              .height(18)
              .borderRadius(9)
              .backgroundColor(Color.Transparent)
              .border({
                width: 1.5,
                color: this.selected ? this.palette().accent : this.palette().textMuted
              })
            if (this.selected) {
              Column()
                .width(10)
                .height(10)
                .borderRadius(5)
                .backgroundColor(this.palette().accent)
            }
          }
        }
        .width(20)
        .height(20)

        Text(this.optionText)
          .fontSize(13)
          .fontWeight((this.selected || this.myVoted) ? FontWeight.Medium : FontWeight.Normal)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        if (this.myVoted) {
          Text(this.strings.myVoteBadge)
            .fontSize(10)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .padding({ left: 6, right: 6, top: 2, bottom: 2 })
            .borderRadius(6)
        }

        if (this.countsVisible) {
          Text(`${this.voteCount}${this.strings.votesUnit} · ${this.percentage.toFixed(1)}%`)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor((this.selected || this.myVoted) ? this.palette().accent : this.palette().textSub)
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.sampleVotersLine().length > 0) {
        Text(this.sampleVotersLine())
          .fontSize(11)
          .fontColor(this.palette().textMuted)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .padding({ left: 28 })
          .width('100%')
      }
    }
    .width('100%')
    .padding({ left: 10, right: 10, top: 8, bottom: 8 })
    .width('100%')
    .borderRadius(10)
    .linearGradient({
      angle: 90,
      colors: [
        [this.progressColor(), 0],
        [this.progressColor(), this.clampedPercent() / 100],
        [this.palette().surface, this.clampedPercent() / 100],
        [this.palette().surface, 1]
      ]
    })
    .border({
      width: (this.selected || this.myVoted) ? 1.5 : 1,
      color: (this.selected || this.myVoted) ? this.palette().accent : this.palette().border
    })
    .clip(true)
    .onClick(() => {
      if (this.canSelect) {
        this.onToggleSelect(this.pollId, this.optionIndex);
      }
    })
  }
}
