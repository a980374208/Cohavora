// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  ANN_STORAGE_COLOR,
  ANN_STORAGE_DRAW_MODE,
  ANN_STORAGE_TOOL,
  AnnotationStrings
} from 'feature_annotation';
import { AppSessionController } from '../AppSessionController';

interface ToolbarColorSpec {
  argb: number;
  hex: string;
}

const TOOLBAR_COLORS: Array<ToolbarColorSpec> = [
  { argb: 0xFFEF4444, hex: '#FFEF4444' },
  { argb: 0xFFF59E0B, hex: '#FFF59E0B' },
  { argb: 0xFF10B981, hex: '#FF10B981' },
  { argb: 0xFF3B82F6, hex: '#FF3B82F6' }
];

@Entry
@Component
struct AnnotationToolbarWindowPage {
  @StorageLink(ANN_STORAGE_DRAW_MODE) drawMode: boolean = true;
  @StorageLink(ANN_STORAGE_TOOL) selectedTool: string = 'pen';
  @StorageLink(ANN_STORAGE_COLOR) selectedColor: number = 0xFFEF4444;
  private controller: AppSessionController | null = null;
  private lastDragOffsetX: number = 0;
  private lastDragOffsetY: number = 0;

  aboutToAppear(): void {
    this.controller = AppSessionController.getExisting();
  }

  build() {
    Row({ space: 4 }) {
      Column() {
        SymbolGlyph($r('sys.symbol.line_3_horizontal'))
          .fontSize(14)
          .fontColor(['#CCFFFFFF'])
          .accessibilityLevel('no')
      }
      .width(24)
      .height(34)
      .justifyContent(FlexAlign.Center)
      .alignItems(HorizontalAlign.Center)
      .borderRadius(10)
      .backgroundColor('#22FFFFFF')
      .accessibilityText(AnnotationStrings.dragHandleLabel())
      .gesture(
        PanGesture({ fingers: 1, distance: 2 })
          .onActionStart(() => {
            this.lastDragOffsetX = 0;
            this.lastDragOffsetY = 0;
          })
          .onActionUpdate((event: GestureEvent) => {
            const dx: number = event.offsetX - this.lastDragOffsetX;
            const dy: number = event.offsetY - this.lastDragOffsetY;
            this.lastDragOffsetX = event.offsetX;
            this.lastDragOffsetY = event.offsetY;
            this.controller?.getSubWindowController().moveToolbarBy(dx, dy);
          })
          .onActionEnd(() => {
            this.lastDragOffsetX = 0;
            this.lastDragOffsetY = 0;
          })
      )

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
            .accessibilityText(this.drawMode ? AnnotationStrings.passThroughLabel() : AnnotationStrings.drawModeLabel())
            .onClick(() => {
              const ctrl = this.controller?.getSubWindowController();
              if (ctrl !== undefined && ctrl !== null) {
                ctrl.toggleDrawMode();
              }
            })

          Button(AnnotationStrings.toolPen())
            .height(34)
            .fontSize(11)
            .fontColor(this.selectedTool === 'pen' ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.selectedTool === 'pen' ? '#FF2DD4BF' : '#2EFFFFFF')
            .borderRadius(12)
            .padding({ left: 6, right: 6 })
            .accessibilityText(AnnotationStrings.toolPen())
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedTool('pen');
            })

          Button(AnnotationStrings.toolHighlight())
            .height(34)
            .fontSize(11)
            .fontColor(this.selectedTool === 'highlight' ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.selectedTool === 'highlight' ? '#FF2DD4BF' : '#2EFFFFFF')
            .borderRadius(12)
            .padding({ left: 6, right: 6 })
            .accessibilityText(AnnotationStrings.toolHighlight())
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedTool('highlight');
            })

          Button(AnnotationStrings.toolEraser())
            .height(34)
            .fontSize(11)
            .fontColor(this.selectedTool === 'eraser' ? '#FF0B111A' : '#FFFFFFFF')
            .backgroundColor(this.selectedTool === 'eraser' ? '#FF2DD4BF' : '#2EFFFFFF')
            .borderRadius(12)
            .padding({ left: 6, right: 6 })
            .accessibilityText(AnnotationStrings.toolEraser())
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedTool('eraser');
            })

          Button({ type: ButtonType.Circle }) {}
            .width(22)
            .height(22)
            .backgroundColor(TOOLBAR_COLORS[0].hex)
            .border({ width: this.selectedColor === TOOLBAR_COLORS[0].argb ? 2 : 1, color: '#FFFFFFFF' })
            .accessibilityText(AnnotationStrings.colorChoiceLabel(TOOLBAR_COLORS[0].hex))
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedColor(TOOLBAR_COLORS[0].argb);
            })

          Button({ type: ButtonType.Circle }) {}
            .width(22)
            .height(22)
            .backgroundColor(TOOLBAR_COLORS[1].hex)
            .border({ width: this.selectedColor === TOOLBAR_COLORS[1].argb ? 2 : 1, color: '#FFFFFFFF' })
            .accessibilityText(AnnotationStrings.colorChoiceLabel(TOOLBAR_COLORS[1].hex))
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedColor(TOOLBAR_COLORS[1].argb);
            })

          Button({ type: ButtonType.Circle }) {}
            .width(22)
            .height(22)
            .backgroundColor(TOOLBAR_COLORS[2].hex)
            .border({ width: this.selectedColor === TOOLBAR_COLORS[2].argb ? 2 : 1, color: '#FFFFFFFF' })
            .accessibilityText(AnnotationStrings.colorChoiceLabel(TOOLBAR_COLORS[2].hex))
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedColor(TOOLBAR_COLORS[2].argb);
            })

          Button({ type: ButtonType.Circle }) {}
            .width(22)
            .height(22)
            .backgroundColor(TOOLBAR_COLORS[3].hex)
            .border({ width: this.selectedColor === TOOLBAR_COLORS[3].argb ? 2 : 1, color: '#FFFFFFFF' })
            .accessibilityText(AnnotationStrings.colorChoiceLabel(TOOLBAR_COLORS[3].hex))
            .onClick(() => {
              this.controller?.getSubWindowController().setSelectedColor(TOOLBAR_COLORS[3].argb);
            })

          Button(AnnotationStrings.undo())
            .height(34)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#2EFFFFFF')
            .borderRadius(12)
            .padding({ left: 6, right: 6 })
            .accessibilityText(AnnotationStrings.undo())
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
            .accessibilityText(AnnotationStrings.clear())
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
            .accessibilityText(AnnotationStrings.exit())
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
            .accessibilityText(AnnotationStrings.stopShare())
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
      .layoutWeight(1)
      .height('100%')
    }
    .alignItems(VerticalAlign.Center)
    .width('100%')
    .height('100%')
    .padding({ left: 6, right: 6, top: 6, bottom: 6 })
    .borderRadius(18)
    .backgroundColor('#EE111824')
    .border({ width: 1, color: '#38FFFFFF' })
  }
}
