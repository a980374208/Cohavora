// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class WhiteboardStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() === 'en';
  }

  public static title(): string {
    return WhiteboardStrings.isEn() ? 'Interactive Whiteboard' : '互动白板';
  }

  public static back(): string {
    return WhiteboardStrings.isEn() ? 'Back' : '返回';
  }

  public static close(): string {
    return WhiteboardStrings.isEn() ? 'Close' : '关闭';
  }

  public static toolPen(): string {
    return WhiteboardStrings.isEn() ? 'Pen' : '画笔';
  }

  public static toolHighlighter(): string {
    return WhiteboardStrings.isEn() ? 'Highlight' : '荧光笔';
  }

  public static toolLaser(): string {
    return WhiteboardStrings.isEn() ? 'Laser' : '激光笔';
  }

  public static toolLine(): string {
    return WhiteboardStrings.isEn() ? 'Line' : '直线';
  }

  public static toolArrow(): string {
    return WhiteboardStrings.isEn() ? 'Arrow' : '箭头';
  }

  public static toolRect(): string {
    return WhiteboardStrings.isEn() ? 'Rect' : '矩形';
  }

  public static toolEllipse(): string {
    return WhiteboardStrings.isEn() ? 'Ellipse' : '椭圆';
  }

  public static toolText(): string {
    return WhiteboardStrings.isEn() ? 'Text' : '文字';
  }

  public static toolEraser(): string {
    return WhiteboardStrings.isEn() ? 'Eraser' : '橡皮';
  }

  public static toolSelectMove(): string {
    return WhiteboardStrings.isEn() ? 'Move' : '移动';
  }

  public static blackboard(): string {
    return WhiteboardStrings.isEn() ? 'Blackboard' : '黑板';
  }

  public static whitepaper(): string {
    return WhiteboardStrings.isEn() ? 'Whiteboard' : '白纸';
  }

  public static undo(): string {
    return WhiteboardStrings.isEn() ? 'Undo' : '撤销';
  }

  public static redo(): string {
    return WhiteboardStrings.isEn() ? 'Redo' : '重做';
  }

  public static clear(): string {
    return WhiteboardStrings.isEn() ? 'Clear' : '清空';
  }

  public static hostLockOn(): string {
    return WhiteboardStrings.isEn() ? 'Locked' : '仅主讲可写';
  }

  public static hostLockedEditable(): string {
    return WhiteboardStrings.isEn() ? 'Locked · Only the host can edit or unlock' : '已锁定 · 仅主持人可编辑或解锁';
  }

  public static hostLockOff(): string {
    return WhiteboardStrings.isEn() ? 'Co-draw' : '全员可写';
  }

  public static readOnlyHint(): string {
    return WhiteboardStrings.isEn() ? 'Host locked editing' : '主持人已锁定协作编辑';
  }

  public static pageLabel(index: number): string {
    return WhiteboardStrings.isEn() ? `Page ${index}` : `第${index}页`;
  }

  public static addPage(): string {
    return '+';
  }

  public static textDialogTitle(): string {
    return WhiteboardStrings.isEn() ? 'Insert Text Annotation' : '插入白板文字';
  }

  public static textPlaceholder(): string {
    return WhiteboardStrings.isEn() ? 'Type note here...' : '请输入白板文字...';
  }

  public static insertAction(): string {
    return WhiteboardStrings.isEn() ? 'Insert' : '确认添加';
  }

  public static cancel(): string {
    return WhiteboardStrings.isEn() ? 'Cancel' : '取消';
  }

  public static toolPan(): string {
    return WhiteboardStrings.isEn() ? 'Pan' : '漫游';
  }

  public static resetZoom(): string {
    return WhiteboardStrings.isEn() ? 'Reset View' : '重置视角';
  }

  public static exportPng(): string {
    return WhiteboardStrings.isEn() ? 'Export PNG' : '导出 PNG';
  }

  public static exportShort(): string {
    return WhiteboardStrings.isEn() ? 'Export' : '导出';
  }

  public static landscapeToggle(isLandscape: boolean): string {
    if (isLandscape) {
      return WhiteboardStrings.isEn() ? 'Portrait' : '竖屏';
    }
    return WhiteboardStrings.isEn() ? 'Landscape' : '横屏';
  }

  public static exportPngSaved(): string {
    return WhiteboardStrings.isEn() ? 'Whiteboard saved as PNG' : '白板已导出为 PNG 图片';
  }

  public static syncWaitingHost(): string {
    return WhiteboardStrings.isEn() ? 'Confirming host…' : '等待主持人确认…';
  }

  public static syncing(): string {
    return WhiteboardStrings.isEn() ? 'Syncing…' : '同步中…';
  }

  public static syncedRevision(rev: number): string {
    return WhiteboardStrings.isEn() ? `Synced · v${rev}` : `已同步 · 版本 ${rev}`;
  }

  public static readOnlyBrowse(): string {
    return WhiteboardStrings.isEn() ? 'Read-only' : '只读浏览';
  }

  public static hostLeftFrozen(): string {
    return WhiteboardStrings.isEn() ? 'Host left · Frozen' : '主持人离开 · 已冻结';
  }

  public static onlyHostSwitchPage(): string {
    return WhiteboardStrings.isEn() ? 'Only the host can switch pages' : '仅主持人可切换白板页面';
  }

  public static onlyHostAddPage(): string {
    return WhiteboardStrings.isEn() ? 'Only the host can add pages' : '仅主持人可新增白板页';
  }

  public static onlyHostClearPage(): string {
    return WhiteboardStrings.isEn() ? 'Only the host can clear this page' : '仅主持人可清空当前页';
  }
}
