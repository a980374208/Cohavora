// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppLocale,
  AppStrings,
  MeetingRecordItem,
  MeetingRecordStatus,
  ScheduledMeetingItem
} from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  CohavoraCard,
  CohavoraPalette,
  StatusBadgePill,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { HomeStrings } from './HomeStrings';
import {
  createPlaceholderHistoryRecord,
  createPlaceholderScheduledItem
} from './HomeTypes';

@Reusable
@Component
export struct ScheduleMeetingDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: ScheduledMeetingItem = createPlaceholderScheduledItem();
  @Prop isActiveMeeting: boolean = false;
  onInspect: (item: ScheduledMeetingItem) => void = (_item: ScheduledMeetingItem) => {};
  onEnter: (item: ScheduledMeetingItem) => void = (_item: ScheduledMeetingItem) => {};
  onCancel: (meetingId: string) => void = (_meetingId: string) => {};

  @State confirmingCancel: boolean = false;

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    if (nextItem !== undefined && nextItem !== null) {
      this.item = nextItem as ScheduledMeetingItem;
    }
    const nextActive: Object | undefined | null = params['isActiveMeeting'];
    if (typeof nextActive === 'boolean') {
      this.isActiveMeeting = nextActive;
    }
    this.confirmingCancel = false;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private statusLabel(): string {
    switch (this.item.status) {
      case MeetingRecordStatus.IN_PROGRESS:
        return HomeStrings.tr('status_live', this.appLangCode);
      case MeetingRecordStatus.ENDED:
        return HomeStrings.tr('status_ended', this.appLangCode);
      case MeetingRecordStatus.CANCELLED:
        return HomeStrings.tr('status_cancelled', this.appLangCode);
      case MeetingRecordStatus.UNKNOWN:
        return HomeStrings.tr('status_unsupported', this.appLangCode);
      default:
        return HomeStrings.tr('status_scheduled', this.appLangCode);
    }
  }

  private statusTone(): StatusBadgeTone {
    switch (this.item.status) {
      case MeetingRecordStatus.IN_PROGRESS:
        return StatusBadgeTone.SUCCESS;
      case MeetingRecordStatus.ENDED:
        return StatusBadgeTone.NEUTRAL;
      case MeetingRecordStatus.CANCELLED:
        return StatusBadgeTone.DANGER;
      case MeetingRecordStatus.UNKNOWN:
        return StatusBadgeTone.WARNING;
      default:
        return StatusBadgeTone.ACCENT;
    }
  }

  build() {
    CohavoraCard({ glass: true, cardPadding: 14, cardRadius: 18 }) {
      Column({ space: 8 }) {
        Row() {
          Column({ space: 6 }) {
            Row({ space: 6 }) {
              StatusBadgePill({
                text: this.statusLabel(),
                tone: this.statusTone()
              })
              if (this.item.hasPassword) {
                StatusBadgePill({
                  text: 'PWD',
                  tone: StatusBadgeTone.WARNING
                })
              }
              if (this.item.isInstant) {
                StatusBadgePill({
                  text: 'LIVE',
                  tone: StatusBadgeTone.ACCENT
                })
              }
            }

            Text(this.item.title)
              .fontSize(14.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            Text(
              `${AppLocale.formatMonthDayTime(this.item.startTimeMs)} · ${HomeStrings.fmt('duration_min', this.appLangCode, this.item.durationMinutes)} · ${this.item.meetingNumber}`
            )
              .fontSize(11.5)
              .fontColor(this.palette().textSub)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            if (this.item.hostName.length > 0) {
              Text(HomeStrings.fmt('host_prefix', this.appLangCode, this.item.hostName))
                .fontSize(11)
                .fontColor(this.palette().textMuted)
                .maxLines(1)
            }
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          Column({ space: 6 }) {
            if (this.item.status !== MeetingRecordStatus.UNKNOWN && (this.item.canJoin || this.isActiveMeeting)) {
              Button(
                this.isActiveMeeting
                  ? HomeStrings.tr('return_meeting_btn', this.appLangCode)
                  : (this.item.status === MeetingRecordStatus.IN_PROGRESS
                    ? HomeStrings.tr('btn_join_now', this.appLangCode)
                    : HomeStrings.tr('btn_enter', this.appLangCode))
              )
                .height(34)
                .borderRadius(999)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(
                  (this.isActiveMeeting || this.item.status === MeetingRecordStatus.IN_PROGRESS)
                    ? this.palette().onAccent
                    : this.palette().accent
                )
                .backgroundColor(
                  (this.isActiveMeeting || this.item.status === MeetingRecordStatus.IN_PROGRESS)
                    ? this.palette().accent
                    : this.palette().accentSoft
                )
                .onClick(() => {
                  this.onEnter(this.item);
                })
            }

            if (this.item.canCancel && !this.confirmingCancel) {
              Button(HomeStrings.tr('btn_cancel', this.appLangCode))
                .height(28)
                .borderRadius(999)
                .fontSize(11)
                .fontColor(this.palette().textSub)
                .backgroundColor(this.palette().surfaceAlt)
                .onClick(() => {
                  this.confirmingCancel = true;
                })
            }
          }
          .alignItems(HorizontalAlign.End)
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (this.confirmingCancel) {
          Row({ space: 8 }) {
            Text(HomeStrings.tr('detail_cancel_prompt', this.appLangCode))
              .fontSize(11.5)
              .fontColor(this.palette().danger)
              .layoutWeight(1)
            Button(HomeStrings.tr('btn_keep', this.appLangCode))
              .height(28)
              .borderRadius(999)
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .onClick(() => {
                this.confirmingCancel = false;
              })
            Button(HomeStrings.tr('btn_confirm_cancel', this.appLangCode))
              .height(28)
              .borderRadius(999)
              .fontSize(11)
              .fontColor('#FFFFFFFF')
              .backgroundColor(this.palette().danger)
              .onClick(() => {
                this.confirmingCancel = false;
                this.onCancel(this.item.meetingId);
              })
          }
          .width('100%')
          .padding(8)
          .borderRadius(12)
          .backgroundColor(this.palette().dangerSoft)
          .alignItems(VerticalAlign.Center)
        }
      }
      .width('100%')
      .onClick(() => {
        if (this.item.status !== MeetingRecordStatus.UNKNOWN) {
          this.onInspect(this.item);
        }
      })
    }
  }
}

@Reusable
@Component
export struct MeetingHistoryDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop record: MeetingRecordItem = createPlaceholderHistoryRecord();
  onInspectRecord: (record: MeetingRecordItem) => void = (_record: MeetingRecordItem) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextRecord: Object | undefined | null = params['record'];
    if (nextRecord !== undefined && nextRecord !== null) {
      this.record = nextRecord as MeetingRecordItem;
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
      Column({ space: 6 }) {
        Row({ space: 6 }) {
          Text(this.record.title)
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.record.transcriptPath.length > 0) {
            StatusBadgePill({
              text: HomeStrings.tr('has_transcript', this.appLangCode),
              tone: StatusBadgeTone.ACCENT
            })
          }
          if (this.record.recordingPath.length > 0) {
            StatusBadgePill({
              text: HomeStrings.tr('has_recording', this.appLangCode),
              tone: StatusBadgeTone.SUCCESS
            })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Text(
          `${AppLocale.formatMonthDayTime(this.record.startTimeMs)} · ${AppLocale.formatDurationMs(Math.max(0, this.record.endTimeMs - this.record.startTimeMs))} · ${HomeStrings.fmt('participants_count', this.appLangCode, this.record.participantCount)}`
        )
          .fontSize(11.5)
          .fontColor(this.palette().textSub)
          .maxLines(1)

        if (this.record.summaryText.trim().length > 0) {
          Text(this.record.summaryText)
            .fontSize(12)
            .fontColor(this.palette().textMuted)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .width('100%')
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)
      .onClick(() => {
        this.onInspectRecord(this.record);
      })
    }
  }
}
