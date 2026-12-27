// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class AnnotationStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() !== 'zh';
  }

  public static title(): string {
    return AppStrings.getOr('annotation.title', '屏幕实时批注', 'Screen Annotation');
  }

  public static drawModeLabel(): string {
    return AppStrings.getOr('annotation.drawModeLabel', '绘制中', 'Draw');
  }

  public static passThroughLabel(): string {
    return AppStrings.getOr('annotation.passThroughLabel', '穿透操作', 'Pass-through');
  }

  public static drawModeHint(): string {
    return AppStrings.getOr('annotation.drawModeHint', '批注模式已开启 · 点击悬浮球切换穿透', 'Draw mode active · Tap ball to pass through');
  }

  public static passThroughHint(): string {
    return AppStrings.getOr('annotation.passThroughHint', '穿透模式 · 可直接操作共享画面', 'Pass-through active · Tap ball to resume drawing');
  }

  public static toolPen(): string {
    return AppStrings.getOr('annotation.toolPen', '画笔', 'Pen');
  }

  public static toolHighlight(): string {
    return AppStrings.getOr('annotation.toolHighlight', '荧光笔', 'Highlight');
  }

  public static toolLine(): string {
    return AppStrings.getOr('annotation.toolLine', '直线', 'Line');
  }

  public static toolRect(): string {
    return AppStrings.getOr('annotation.toolRect', '矩形', 'Rect');
  }

  public static toolEllipse(): string {
    return AppStrings.getOr('annotation.toolEllipse', '椭圆', 'Ellipse');
  }

  public static toolArrow(): string {
    return AppStrings.getOr('annotation.toolArrow', '箭头', 'Arrow');
  }

  public static toolText(): string {
    return AppStrings.getOr('annotation.toolText', '文字', 'Text');
  }

  public static toolEraser(): string {
    return AppStrings.getOr('annotation.toolEraser', '橡皮', 'Eraser');
  }

  public static toolLaser(): string {
    return AppStrings.getOr('annotation.toolLaser', '激光', 'Laser');
  }

  public static undo(): string {
    return AppStrings.getOr('annotation.undo', '撤销', 'Undo');
  }

  public static clear(): string {
    return AppStrings.getOr('annotation.clear', '清除我的批注', 'Clear Mine');
  }

  public static exit(): string {
    return AppStrings.getOr('annotation.exit', '退出', 'Exit');
  }

  public static subWindowActive(): string {
    return AppStrings.getOr('annotation.subWindowActive', 'SubWindow 批注浮层', 'SubWindow Overlay');
  }

  public static inlineActive(): string {
    return AppStrings.getOr('annotation.inlineActive', '画布内嵌批注', 'Inline Overlay');
  }

  public static textDialogTitle(): string {
    return AppStrings.getOr('annotation.textDialogTitle', '添加屏幕批注文字', 'Add Annotation Label');
  }

  public static textPlaceholder(): string {
    return AppStrings.getOr('annotation.textPlaceholder', '请输入批注内容...', 'Enter note...');
  }

  public static confirm(): string {
    return AppStrings.getOr('annotation.confirm', '确定', 'Add');
  }

  public static cancel(): string {
    return AppStrings.getOr('annotation.cancel', '取消', 'Cancel');
  }

  public static stopShare(): string {
    return AppStrings.getOr('annotation.stopShare', '停止共享', 'Stop Share');
  }

  public static dragHandleLabel(): string {
    return AppStrings.getOr('annotation.dragHandleLabel', '拖拽批注工具栏', 'Drag annotation toolbar');
  }

  public static colorChoiceLabel(colorHex: string): string {
    if (AnnotationStrings.isEn()) {
      if (colorHex === '#FFEF4444') return 'Red ink';
      if (colorHex === '#FFF59E0B') return 'Amber ink';
      if (colorHex === '#FF10B981') return 'Green ink';
      return 'Blue ink';
    }
    if (colorHex === '#FFEF4444') return '红色画笔';
    if (colorHex === '#FFF59E0B') return '橙黄画笔';
    if (colorHex === '#FF10B981') return '绿色画笔';
    return '蓝色画笔';
  }
}
