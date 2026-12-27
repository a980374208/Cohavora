// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class WhiteboardStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() !== 'zh';
  }

  public static title(): string {
    return AppStrings.getOr('whiteboard.title', '互动白板', 'Interactive Whiteboard');
  }

  public static back(): string {
    return AppStrings.getOr('whiteboard.back', '返回', 'Back');
  }

  public static close(): string {
    return AppStrings.getOr('whiteboard.close', '关闭', 'Close');
  }

  public static toolPen(): string {
    return AppStrings.getOr('whiteboard.toolPen', '画笔', 'Pen');
  }

  public static toolHighlighter(): string {
    return AppStrings.getOr('whiteboard.toolHighlighter', '荧光笔', 'Highlight');
  }

  public static toolLaser(): string {
    return AppStrings.getOr('whiteboard.toolLaser', '激光笔', 'Laser');
  }

  public static toolLine(): string {
    return AppStrings.getOr('whiteboard.toolLine', '直线', 'Line');
  }

  public static toolArrow(): string {
    return AppStrings.getOr('whiteboard.toolArrow', '箭头', 'Arrow');
  }

  public static toolRect(): string {
    return AppStrings.getOr('whiteboard.toolRect', '矩形', 'Rect');
  }

  public static toolEllipse(): string {
    return AppStrings.getOr('whiteboard.toolEllipse', '椭圆', 'Ellipse');
  }

  public static toolText(): string {
    return AppStrings.getOr('whiteboard.toolText', '文字', 'Text');
  }

  public static toolEraser(): string {
    return AppStrings.getOr('whiteboard.toolEraser', '橡皮', 'Eraser');
  }

  public static toolSelectMove(): string {
    return AppStrings.getOr('whiteboard.toolSelectMove', '移动', 'Move');
  }

  public static blackboard(): string {
    return AppStrings.getOr('whiteboard.blackboard', '黑板', 'Blackboard');
  }

  public static whitepaper(): string {
    return AppStrings.getOr('whiteboard.whitepaper', '白纸', 'Whiteboard');
  }

  public static undo(): string {
    return AppStrings.getOr('whiteboard.undo', '撤销', 'Undo');
  }

  public static redo(): string {
    return AppStrings.getOr('whiteboard.redo', '重做', 'Redo');
  }

  public static clear(): string {
    return AppStrings.getOr('whiteboard.clear', '清空', 'Clear');
  }

  public static hostLockOn(): string {
    return AppStrings.getOr('whiteboard.hostLockOn', '仅主讲可写', 'Locked');
  }

  public static hostLockedEditable(): string {
    return AppStrings.getOr('whiteboard.hostLockedEditable', '已锁定 · 仅主持人可编辑或解锁', 'Locked · Only the host can edit or unlock');
  }

  public static hostLockOff(): string {
    return AppStrings.getOr('whiteboard.hostLockOff', '全员可写', 'Co-draw');
  }

  public static readOnlyHint(): string {
    return AppStrings.getOr('whiteboard.readOnlyHint', '主持人已锁定协作编辑', 'Host locked editing');
  }

  public static pageLabel(index: number): string {
    return AppStrings.formatOr('whiteboard.pageLabel_tpl0', '第{0}页', 'Page {0}', index);
  }

  public static addPage(): string {
    return '+';
  }

  public static textDialogTitle(): string {
    return AppStrings.getOr('whiteboard.textDialogTitle', '插入白板文字', 'Insert Text Annotation');
  }

  public static textPlaceholder(): string {
    return AppStrings.getOr('whiteboard.textPlaceholder', '请输入白板文字...', 'Type note here...');
  }

  public static insertAction(): string {
    return AppStrings.getOr('whiteboard.insertAction', '确认添加', 'Insert');
  }

  public static cancel(): string {
    return AppStrings.getOr('whiteboard.cancel', '取消', 'Cancel');
  }

  public static toolPan(): string {
    return AppStrings.getOr('whiteboard.toolPan', '漫游', 'Pan');
  }

  public static resetZoom(): string {
    return AppStrings.getOr('whiteboard.resetZoom', '重置视角', 'Reset View');
  }

  public static exportPng(): string {
    return AppStrings.getOr('whiteboard.exportPng', '导出 PNG', 'Export PNG');
  }

  public static exportShort(): string {
    return AppStrings.getOr('whiteboard.exportShort', '导出', 'Export');
  }

  public static landscapeToggle(isLandscape: boolean): string {
    if (isLandscape) {
      return AppStrings.getOr('whiteboard.landscapeToggle', '竖屏', 'Portrait');
    }
    return AppStrings.getOr('whiteboard.landscapeToggle_1', '横屏', 'Landscape');
  }

  public static exportPngSaved(): string {
    return AppStrings.getOr('whiteboard.exportPngSaved', '白板已导出为 PNG 图片', 'Whiteboard saved as PNG');
  }

  public static syncWaitingHost(): string {
    return AppStrings.getOr('whiteboard.syncWaitingHost', '等待主持人确认…', 'Confirming host…');
  }

  public static syncing(): string {
    return AppStrings.getOr('whiteboard.syncing', '同步中…', 'Syncing…');
  }

  public static syncedRevision(rev: number): string {
    return AppStrings.formatOr('whiteboard.syncedRevision_tpl0', '已同步 · 版本 {0}', 'Synced · v{0}', rev);
  }

  public static readOnlyBrowse(): string {
    return AppStrings.getOr('whiteboard.readOnlyBrowse', '只读浏览', 'Read-only');
  }

  public static hostLeftFrozen(): string {
    return AppStrings.getOr('whiteboard.hostLeftFrozen', '主持人离开 · 已冻结', 'Host left · Frozen');
  }

  public static onlyHostSwitchPage(): string {
    return AppStrings.getOr('whiteboard.onlyHostSwitchPage', '仅主持人可切换白板页面', 'Only the host can switch pages');
  }

  public static onlyHostAddPage(): string {
    return AppStrings.getOr('whiteboard.onlyHostAddPage', '仅主持人可新增白板页', 'Only the host can add pages');
  }

  public static onlyHostClearPage(): string {
    return AppStrings.getOr('whiteboard.onlyHostClearPage', '仅主持人可清空当前页', 'Only the host can clear this page');
  }
}
