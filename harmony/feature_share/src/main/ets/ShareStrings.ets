// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class ShareStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() !== 'zh';
  }

  public static title(): string {
    return AppStrings.getOr('share.title', '屏幕共享控制台', 'Screen Share Console');
  }

  public static subtitleStandalone(): string {
    return AppStrings.getOr('share.subtitleStandalone', '配置隐私保护、系统音频采集与实时共享控制', 'Configure protection, audio capture and screen sharing state');
  }

  public static subtitleRemoteWatching(sharerName: string): string {
    const name: string = sharerName.trim().length > 0 ? sharerName : (AppStrings.getOr('share.subtitleRemoteWatching', '参会人', 'Participant'));
    return AppStrings.formatOr('share.subtitleRemoteWatching_tpl0', '正在观看 {0} 的屏幕共享', 'Viewing {0}\'s shared screen', name);
  }

  public static back(): string {
    return AppStrings.getOr('share.back', '返回', 'Back');
  }

  public static close(): string {
    return AppStrings.getOr('share.close', '关闭', 'Close');
  }

  public static statusSharing(): string {
    return AppStrings.getOr('share.statusSharing', '正在共享', 'Sharing Live');
  }

  public static statusPaused(): string {
    return AppStrings.getOr('share.statusPaused', '共享已暂停', 'Share Paused');
  }

  public static statusStandby(): string {
    return AppStrings.getOr('share.statusStandby', '待启动共享', 'Ready to Share');
  }

  public static statusRemoteWatching(): string {
    return AppStrings.getOr('share.statusRemoteWatching', '远端共享', 'Remote Screen');
  }

  public static protectSheetTitle(): string {
    return AppStrings.getOr('share.protectSheetTitle', '屏幕共享与隐私保护', 'Screen Share & Privacy');
  }

  public static protectSheetSubtitle(): string {
    return AppStrings.getOr('share.protectSheetSubtitle', '共享屏幕前可按需调整声音、隐私遮罩与悬浮控制条', 'Review security and capture options before sharing your screen');
  }

  public static systemAudioTitle(): string {
    return AppStrings.getOr('share.systemAudioTitle', '共享设备声音', 'Share System Audio');
  }

  public static systemAudioDesc(): string {
    return AppStrings.getOr('share.systemAudioDesc', '同步采集系统/媒体播放声音发送给参会成员', 'Broadcast media playback audio alongside your screen');
  }

  public static privacyShieldTitle(): string {
    return AppStrings.getOr('share.privacyShieldTitle', '系统隐私防护遮罩', 'Privacy Window Shield');
  }

  public static privacyShieldDesc(): string {
    return AppStrings.getOr('share.privacyShieldDesc', '开启窗口隐私防护，降低敏感弹窗与密码界面外泄风险', 'Protect sensitive notifications and password dialogs during capture');
  }

  public static callProtectionTitle(): string {
    return AppStrings.getOr('share.callProtectionTitle', '共享期间来电保护', 'Incoming Call Do-Not-Disturb');
  }

  public static callProtectionDesc(): string {
    return AppStrings.getOr('share.callProtectionDesc', '共享屏幕时抑制来电全屏打断，仅保留静默横幅提示', 'Keep incoming call alerts silent from captured frames');
  }

  public static floatingBarTitle(): string {
    return AppStrings.getOr('share.floatingBarTitle', '共享悬浮控制条', 'Floating Share Toolbar');
  }

  public static floatingBarDesc(): string {
    return AppStrings.getOr('share.floatingBarDesc', '显示可拖动悬浮条，随时暂停、标注、切换声音或停止共享', 'Show draggable mini bar for pause, audio, annotation and stop');
  }

  public static floatingPermissionHint(): string {
    return AppStrings.getOr('share.floatingPermissionHint', '检查悬浮控制能力', 'Check Floating Window Capability');
  }

  public static floatingPermissionChecked(): string {
    return AppStrings.getOr('share.floatingPermissionChecked', '应用内悬浮条与 SubWindow 批注能力已就绪', 'In-app overlay and SubWindow annotation ready');
  }

  public static qualityPresetTitle(): string {
    return AppStrings.getOr('share.qualityPresetTitle', '共享画质偏好', 'Quality Preference');
  }

  public static qualitySmooth(): string {
    return AppStrings.getOr('share.qualitySmooth', '流畅优先 (30fps)', 'Smooth (30fps)');
  }

  public static qualityClarity(): string {
    return AppStrings.getOr('share.qualityClarity', '高清画质优先', 'Clarity HD');
  }

  public static skipPromptLabel(): string {
    return AppStrings.getOr('share.skipPromptLabel', '下次直接开始共享，不再弹出此保护确认', 'Do not show this checklist next time');
  }

  public static startSharing(): string {
    return AppStrings.getOr('share.startSharing', '开始共享屏幕', 'Start Screen Share');
  }

  public static activeSheetTitle(): string {
    return AppStrings.getOr('share.activeSheetTitle', '当前屏幕共享控制', 'Active Screen Share');
  }

  public static pauseShare(): string {
    return AppStrings.getOr('share.pauseShare', '暂停共享', 'Pause Share');
  }

  public static resumeShare(): string {
    return AppStrings.getOr('share.resumeShare', '恢复共享', 'Resume Share');
  }

  public static startAnnotation(): string {
    return AppStrings.getOr('share.startAnnotation', '开启屏幕批注', 'Annotate Screen');
  }

  public static stopAnnotation(): string {
    return AppStrings.getOr('share.stopAnnotation', '关闭批注', 'Close Annotation');
  }

  public static openConsole(): string {
    return AppStrings.getOr('share.openConsole', '打开完整共享控制台', 'Open Share Console');
  }

  public static stopSharing(): string {
    return AppStrings.getOr('share.stopSharing', '停止共享', 'Stop Sharing');
  }

  public static audioOnShort(): string {
    return AppStrings.getOr('share.audioOnShort', '声音已开', 'Audio On');
  }

  public static audioOffShort(): string {
    return AppStrings.getOr('share.audioOffShort', '声音已关', 'Audio Off');
  }

  public static privacyOnShort(): string {
    return AppStrings.getOr('share.privacyOnShort', '隐私已开', 'Privacy On');
  }

  public static collapse(): string {
    return AppStrings.getOr('share.collapse', '收起', 'Collapse');
  }

  public static expand(): string {
    return AppStrings.getOr('share.expand', '共享中', 'Sharing');
  }

  public static rotateViewport(): string {
    return AppStrings.getOr('share.rotateViewport', '旋转', 'Rotate');
  }

  public static resetZoom(): string {
    return AppStrings.getOr('share.resetZoom', '重置缩放', '1.0x Reset');
  }

  public static remoteControlTitle(): string {
    return AppStrings.getOr('share.remoteControlTitle', '远程控制', 'Remote Control');
  }

  public static remoteControlActive(): string {
    return AppStrings.getOr('share.remoteControlActive', '远程控制已激活 — 点击或滑动画面即可远端操控', 'Control Active — tap or drag on screen to operate remotely');
  }

  public static remoteControlIdle(): string {
    return AppStrings.getOr('share.remoteControlIdle', '双指缩放画面 · 双击还原比例 · 开启控制后可发送点击与滚动事件', 'Pinch to zoom · Double-tap to reset · Enable control to send pointer input');
  }

  public static requestRemoteControl(): string {
    return AppStrings.getOr('share.requestRemoteControl', '请求远程控制', 'Request Control');
  }

  public static releaseRemoteControl(): string {
    return AppStrings.getOr('share.releaseRemoteControl', '释放远程控制', 'Release Control');
  }

  public static sendTextPlaceholder(): string {
    return AppStrings.getOr('share.sendTextPlaceholder', '发送远端文本输入...', 'Send remote key text...');
  }

  public static sendKeyText(): string {
    return AppStrings.getOr('share.sendKeyText', '发送', 'Send');
  }

  public static wirelessTipsTitle(): string {
    return AppStrings.getOr('share.wirelessTipsTitle', '鸿蒙系统屏幕采集说明', 'HarmonyOS Screen Capture Notice');
  }

  public static wirelessTipsBody(): string {
    return AppStrings.getOr('share.wirelessTipsBody', '共享期间将保持会议长时后台任务与音视频路由稳定；开启隐私遮罩可防止敏感页面被录屏采集。', 'System audio capture and privacy mask stay bound to the meeting continuous task while sharing is active.');
  }

  public static modeWatchRemote(): string {
    return AppStrings.getOr('share.modeWatchRemote', '观看远端共享', 'Remote Screen');
  }

  public static modeLocalConsole(): string {
    return AppStrings.getOr('share.modeLocalConsole', '本地共享控制台', 'Local Console');
  }

  public static sourceSectionTitle(): string {
    return AppStrings.getOr('share.sourceSectionTitle', '选择共享内容源', 'Share Source');
  }

  public static sourceScreenTitle(): string {
    return AppStrings.getOr('share.sourceScreenTitle', '共享屏幕或应用', 'Screen or App Window');
  }

  public static sourceScreenDesc(): string {
    return AppStrings.getOr('share.sourceScreenDesc', '采集整个屏幕或通过系统选择器指定应用窗口', 'Share entire display or choose a specific app window');
  }

  public static sourceDocTitle(): string {
    return AppStrings.getOr('share.sourceDocTitle', '文档 / 图片', 'File / Document');
  }

  public static sourceDocDesc(): string {
    return AppStrings.getOr('share.sourceDocDesc', '选取 PDF / 图片打开预览后共享', 'Open file in PreviewKit and share');
  }

  public static sourceDocPicked(name: string): string {
    return AppStrings.formatOr('share.sourceDocPicked_tpl0', '已就绪：{0}', 'Ready: {0}', name);
  }

  public static sourceBoardTitle(): string {
    return AppStrings.getOr('share.sourceBoardTitle', '互动白板', 'Whiteboard');
  }

  public static sourceBoardDesc(): string {
    return AppStrings.getOr('share.sourceBoardDesc', '切换并广播多人协作矢量白板', 'Launch synced vector whiteboard');
  }

  public static qosCardTitle(): string {
    return AppStrings.getOr('share.qosCardTitle', '实时共享码率与性能统计', 'Live Share Telemetry');
  }

  public static qosStatLine(res: string, fps: number, kbps: number, rtt: number): string {
    return `${res} · ${fps} fps · ${kbps} kbps · ${rtt} ms RTT`;
  }

  public static switchShareSource(): string {
    return AppStrings.getOr('share.switchShareSource', '切换共享窗口/屏幕', 'Switch Window / Screen');
  }

  public static remoteShareEndedBadge(): string {
    return AppStrings.getOr('share.remoteShareEndedBadge', '已结束', 'Ended');
  }

  public static remoteShareEndedTitle(): string {
    return AppStrings.getOr('share.remoteShareEndedTitle', '远端共享已结束', 'Screen Sharing Ended');
  }

  public static remoteShareEndedDesc(): string {
    return AppStrings.getOr('share.remoteShareEndedDesc', '主讲人已停止共享屏幕，您可以返回本地共享控制台或等待下一次共享。', 'The presenter has stopped sharing. Return to the local console or wait for the next share.');
  }

  public static watchTabEmptyTitle(): string {
    return AppStrings.getOr('share.watchTabEmptyTitle', '暂无远端屏幕共享', 'No Active Screen Share');
  }

  public static watchTabEmptyDesc(): string {
    return AppStrings.getOr('share.watchTabEmptyDesc', '参会成员发起共享后，画面将自动呈现在此区域。', 'Shared content from meeting participants will appear here automatically.');
  }

  public static returnLocalConsole(): string {
    return AppStrings.getOr('share.returnLocalConsole', '返回本地控制台', 'Back to Local Console');
  }
}
