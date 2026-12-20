// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  SHARE_BAR_CONTENT_VISIBLE_KEY,
  SHARE_BAR_ELAPSED_KEY,
  SHARE_BAR_PAUSED_KEY
} from '../ScreenShareFloatingController';
import { AppStrings } from 'core_model';
import { AppSessionController } from '../AppSessionController';

@Entry
@Component
struct ScreenShareFloatingBarPage {
  @StorageLink(SHARE_BAR_PAUSED_KEY) paused: boolean = false;
  @StorageLink(SHARE_BAR_ELAPSED_KEY) elapsedText: string = '00:00';
  @StorageLink(SHARE_BAR_CONTENT_VISIBLE_KEY) capturedContentVisible: boolean = true;
  private controller: AppSessionController | null = null;

  aboutToAppear(): void {
    this.controller = AppSessionController.getExisting();
  }

  private pauseLabel(): string {
    if (this.paused) {
      return AppStrings.get('share_bar_resume');
    }
    return AppStrings.get('share_bar_pause');
  }

  private annotateLabel(): string {
    return AppStrings.get('share_bar_annotate');
  }

  private stopLabel(): string {
    return AppStrings.get('share_bar_stop');
  }

  build() {
    Row({ space: 6 }) {
      Row()
        .width(8)
        .height(8)
        .borderRadius(4)
        .backgroundColor(this.paused || !this.capturedContentVisible ? '#FFFBBF24' : '#FF34D399')

      Text(this.elapsedText)
        .fontSize(11.5)
        .fontWeight(FontWeight.Bold)
        .fontColor('#FF34D399')
        .margin({ right: 2 })

      Button(this.pauseLabel())
        .height(30)
        .fontSize(11)
        .fontColor('#FFFFFFFF')
        .backgroundColor(this.paused ? '#FF0D9488' : '#33FFFFFF')
        .borderRadius(10)
        .padding({ left: 8, right: 8 })
        .onClick(() => {
          this.controller?.toggleScreenSharePaused();
        })

      Button(this.annotateLabel())
        .height(30)
        .fontSize(11)
        .fontColor('#FF0B111A')
        .backgroundColor('#FF2DD4BF')
        .borderRadius(10)
        .padding({ left: 8, right: 8 })
        .onClick(() => {
          this.controller?.openSubWindowAnnotation();
        })

      Button(this.stopLabel())
        .height(30)
        .fontSize(11)
        .fontColor('#FFFFFFFF')
        .backgroundColor('#FFEF4444')
        .borderRadius(10)
        .padding({ left: 8, right: 8 })
        .onClick(() => {
          this.controller?.getMeetingEngine().stopScreenShare().catch(() => {});
        })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .alignItems(VerticalAlign.Center)
    .padding({ left: 8, right: 8, top: 4, bottom: 4 })
    .borderRadius(16)
    .backgroundColor('#EB111824')
    .border({ width: 1, color: '#38FFFFFF' })
  }
}
