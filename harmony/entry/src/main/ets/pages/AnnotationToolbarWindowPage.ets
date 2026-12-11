// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  ANN_STORAGE_DRAW_MODE,
  AnnotationStrings
} from 'feature_annotation';
import { AppSessionController } from '../AppSessionController';

@Entry
@Component
struct AnnotationToolbarWindowPage {
  @StorageLink(ANN_STORAGE_DRAW_MODE) drawMode: boolean = true;
  private controller: AppSessionController | null = null;

  aboutToAppear(): void {
    this.controller = AppSessionController.getExisting();
  }

  build() {
    Scroll() {
      Row({ space: 4 }) {
        Button(this.drawMode ? AnnotationStrings.passThroughLabel() : AnnotationStrings.drawModeLabel())
          .height(34)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor('#FF0B111A')
          .backgroundColor(this.drawMode ? '#FFF59E0B' : '#FF2DD4BF')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => {
            const ctrl = this.controller?.getSubWindowController();
            if (ctrl !== undefined && ctrl !== null) {
              ctrl.toggleDrawMode();
            }
          })

        Button(AnnotationStrings.undo())
          .height(34)
          .fontSize(11)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#2EFFFFFF')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => {
            this.controller?.getSubWindowController().dispatchToolbarAction('undo');
          })

        Button(AnnotationStrings.clear())
          .height(34)
          .fontSize(11)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#66EF4444')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => {
            this.controller?.getSubWindowController().dispatchToolbarAction('clear');
          })

        Button(AnnotationStrings.exit())
          .height(34)
          .fontSize(11)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#44FFFFFF')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => {
            this.controller?.getSubWindowController().close();
          })

        Button(AnnotationStrings.stopShare())
          .height(34)
          .fontSize(11)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#FFEF4444')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => {
            const ctrl = this.controller;
            if (ctrl !== null) {
              ctrl.getSubWindowController().close();
              ctrl.getMeetingEngine().stopScreenShare().catch(() => {});
            }
          })
      }
      .height('100%')
      .alignItems(VerticalAlign.Center)
    }
    .scrollable(ScrollDirection.Horizontal)
    .scrollBar(BarState.Off)
    .align(Alignment.Center)
    .width('100%')
    .height('100%')
    .padding({ left: 6, right: 6, top: 6, bottom: 6 })
    .borderRadius(18)
    .backgroundColor('#EE111824')
    .border({ width: 1, color: '#38FFFFFF' })
  }
}
