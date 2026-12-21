// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class AnnotationStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() === 'en';
  }

  public static title(): string {
    return AnnotationStrings.isEn() ? 'Screen Annotation' : '屏幕实时批注';
  }

  public static drawModeLabel(): string {
    return AnnotationStrings.isEn() ? 'Draw' : '绘制中';
  }

  public static passThroughLabel(): string {
    return AnnotationStrings.isEn() ? 'Pass-through' : '穿透操作';
  }

  public static drawModeHint(): string {
    return AnnotationStrings.isEn()
      ? 'Draw mode active · Tap ball to pass through'
      : '批注模式已开启 · 点击悬浮球切换穿透';
  }

  public static passThroughHint(): string {
    return AnnotationStrings.isEn()
      ? 'Pass-through active · Tap ball to resume drawing'
      : '穿透模式 · 可直接操作共享画面';
  }

  public static toolPen(): string {
    return AnnotationStrings.isEn() ? 'Pen' : '画笔';
  }

  public static toolHighlight(): string {
    return AnnotationStrings.isEn() ? 'Highlight' : '荧光笔';
  }

  public static toolLine(): string {
    return AnnotationStrings.isEn() ? 'Line' : '直线';
  }

  public static toolRect(): string {
    return AnnotationStrings.isEn() ? 'Rect' : '矩形';
  }

  public static toolEllipse(): string {
    return AnnotationStrings.isEn() ? 'Ellipse' : '椭圆';
  }

  public static toolArrow(): string {
    return AnnotationStrings.isEn() ? 'Arrow' : '箭头';
  }

  public static toolText(): string {
    return AnnotationStrings.isEn() ? 'Text' : '文字';
  }

  public static toolEraser(): string {
    return AnnotationStrings.isEn() ? 'Eraser' : '橡皮';
  }

  public static toolLaser(): string {
    return AnnotationStrings.isEn() ? 'Laser' : '激光';
  }

  public static undo(): string {
    return AnnotationStrings.isEn() ? 'Undo' : '撤销';
  }

  public static clear(): string {
    return AnnotationStrings.isEn() ? 'Clear Mine' : '清除我的批注';
  }

  public static exit(): string {
    return AnnotationStrings.isEn() ? 'Exit' : '退出';
  }

  public static subWindowActive(): string {
    return AnnotationStrings.isEn() ? 'SubWindow Overlay' : 'SubWindow 批注浮层';
  }

  public static inlineActive(): string {
    return AnnotationStrings.isEn() ? 'Inline Overlay' : '画布内嵌批注';
  }

  public static textDialogTitle(): string {
    return AnnotationStrings.isEn() ? 'Add Annotation Label' : '添加屏幕批注文字';
  }

  public static textPlaceholder(): string {
    return AnnotationStrings.isEn() ? 'Enter note...' : '请输入批注内容...';
  }

  public static confirm(): string {
    return AnnotationStrings.isEn() ? 'Add' : '确定';
  }

  public static cancel(): string {
    return AnnotationStrings.isEn() ? 'Cancel' : '取消';
  }

  public static stopShare(): string {
    return AnnotationStrings.isEn() ? 'Stop Share' : '停止共享';
  }

  public static dragHandleLabel(): string {
    return AnnotationStrings.isEn() ? 'Drag annotation toolbar' : '拖拽批注工具栏';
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
