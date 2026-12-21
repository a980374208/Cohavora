// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  AppLocale,
  ChatMessage
} from 'core_model';
import {
  paletteForMode
} from 'core_designsystem';
import { MeetingStrings } from '../MeetingStrings';

// Note: ChatMessageDelegate is rendered inside Repeat().template() which handles node recycling natively;
// ArkUI forbids combining @ReusableV2 inside Repeat.template().
@ComponentV2
export struct ChatMessageDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param messageId: string = '';
  @Param senderName: string = '';
  @Param text: string = '';
  @Param timestampMs: number = 0;
  @Param isLocal: boolean = false;
  @Param attachmentName: string = '';
  @Param attachmentBytes: number = 0;
  @Param attachmentLocalUri: string = '';
  @Param attachmentMimeType: string = '';
  @Param isPrivate: boolean = false;
  @Param recalled: boolean = false;
  @Param transferProgress: number = -1;
  @Param transferFailed: boolean = false;
  @Event onRecall: (messageId: string) => void = (_id: string) => {};
  @Event onPreviewAttachment: (localUri: string, fileName: string, mimeType: string) => void =
    (_uri: string, _name: string, _mime: string) => {};
  @Event onSaveAttachment: (localUri: string, fileName: string) => void = (_uri: string, _name: string) => {};

  private formatBytes(bytes: number): string {
    if (bytes >= 1024 * 1024) {
      return `${(bytes / (1024 * 1024)).toFixed(1)} MB`;
    }
    if (bytes >= 1024) {
      return `${Math.round(bytes / 1024)} KB`;
    }
    return `${bytes} B`;
  }

  build() {
    Column({ space: 4 }) {
      Row({ space: 6 }) {
        Text(this.senderName)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).textSub)
        if (this.isPrivate) {
          Text(MeetingStrings.privateBadge())
            .fontSize(10)
            .fontColor(paletteForMode(this.themeMode).accent)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .padding({ left: 6, right: 6, top: 1, bottom: 1 })
            .borderRadius(6)
        }
        Text(AppLocale.formatClockTime(this.timestampMs))
          .fontSize(10)
          .fontColor(paletteForMode(this.themeMode).textMuted)
        if (this.isLocal && !this.recalled) {
          Text(MeetingStrings.recallAction())
            .fontSize(10)
            .fontColor(paletteForMode(this.themeMode).textMuted)
            .padding({ left: 4, right: 4 })
            .onClick(() => {
              this.onRecall(this.messageId);
            })
        }
      }
      .width('100%')
      .justifyContent(this.isLocal ? FlexAlign.End : FlexAlign.Start)

      Row() {
        Column({ space: 6 }) {
          if (this.recalled) {
            Text(MeetingStrings.messageRecalled())
              .fontSize(12)
              .fontStyle(FontStyle.Italic)
              .fontColor(this.isLocal ? '#CCFFFFFF' : paletteForMode(this.themeMode).textMuted)
          } else {
            if (this.text.length > 0) {
              Text(this.text)
                .fontSize(14)
                .fontColor(this.isLocal ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).text)
            }
            if (this.attachmentName.length > 0) {
              Column({ space: 4 }) {
                Row({ space: 6 }) {
                  Text(`📎 ${this.attachmentName}`)
                    .fontSize(12)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.isLocal ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).accent)
                    .maxLines(1)
                  if (this.attachmentBytes > 0) {
                    Text(this.formatBytes(this.attachmentBytes))
                      .fontSize(10)
                      .fontColor(this.isLocal ? '#CCFFFFFF' : paletteForMode(this.themeMode).textMuted)
                  }
                }
                if (this.transferFailed) {
                  Text(MeetingStrings.transferFailedLabel())
                    .fontSize(10)
                    .fontColor('#FFEF4444')
                } else if (this.transferProgress >= 0 && this.transferProgress < 100) {
                  Progress({ value: this.transferProgress, total: 100, type: ProgressType.Linear })
                    .width(120)
                    .height(4)
                    .color(this.isLocal ? '#FFFFFFFF' : paletteForMode(this.themeMode).accent)
                } else if (this.attachmentLocalUri.length > 0) {
                  Row({ space: 6 }) {
                    Text(MeetingStrings.attachmentOpenBtn())
                      .fontSize(10)
                      .fontWeight(FontWeight.Medium)
                      .fontColor(this.isLocal ? '#FFFFFFFF' : paletteForMode(this.themeMode).accent)
                      .padding({ left: 8, right: 8, top: 3, bottom: 3 })
                      .borderRadius(8)
                      .backgroundColor(this.isLocal ? '#33FFFFFF' : paletteForMode(this.themeMode).surface)
                      .onClick(() => {
                        this.onPreviewAttachment(
                          this.attachmentLocalUri,
                          this.attachmentName,
                          this.attachmentMimeType
                        );
                      })
                    Text(MeetingStrings.attachmentSaveBtn())
                      .fontSize(10)
                      .fontWeight(FontWeight.Medium)
                      .fontColor(this.isLocal ? '#FFFFFFFF' : paletteForMode(this.themeMode).accent)
                      .padding({ left: 8, right: 8, top: 3, bottom: 3 })
                      .borderRadius(8)
                      .backgroundColor(this.isLocal ? '#33FFFFFF' : paletteForMode(this.themeMode).surface)
                      .onClick(() => {
                        this.onSaveAttachment(this.attachmentLocalUri, this.attachmentName);
                      })
                  }
                }
              }
              .alignItems(HorizontalAlign.Start)
              .padding({ left: 8, right: 8, top: 4, bottom: 4 })
              .borderRadius(10)
              .backgroundColor(this.isLocal ? '#22FFFFFF' : paletteForMode(this.themeMode).accentSoft)
            }
          }
        }
        .alignItems(HorizontalAlign.Start)
        .padding({ left: 12, right: 12, top: 8, bottom: 8 })
        .constraintSize({ maxWidth: '82%' })
        .borderRadius(14)
        .backgroundColor(
          this.isLocal
            ? paletteForMode(this.themeMode).accent
            : paletteForMode(this.themeMode).surfaceAlt
        )
      }
      .width('100%')
      .justifyContent(this.isLocal ? FlexAlign.End : FlexAlign.Start)
    }
    .width('100%')
    .padding({ top: 4, bottom: 4 })
  }
}

export function sameChatMessageRow(a: ChatMessage, b: ChatMessage): boolean {
  const uriA: string = a.attachment !== null ? a.attachment.localUri : '';
  const uriB: string = b.attachment !== null ? b.attachment.localUri : '';
  return (
    a.messageId === b.messageId &&
    a.text === b.text &&
    a.timestampMs === b.timestampMs &&
    a.recalled === b.recalled &&
    a.isPrivate === b.isPrivate &&
    a.transferProgress === b.transferProgress &&
    a.transferFailed === b.transferFailed &&
    uriA === uriB
  );
}
