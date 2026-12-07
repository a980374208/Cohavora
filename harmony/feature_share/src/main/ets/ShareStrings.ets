// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class ShareStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() === 'en';
  }

  public static title(): string {
    return ShareStrings.isEn() ? 'Screen Share Console' : '屏幕共享控制台';
  }

  public static subtitleStandalone(): string {
    return ShareStrings.isEn()
      ? 'Configure protection, audio capture and screen sharing state'
      : '配置隐私保护、系统音频采集与实时共享控制';
  }

  public static subtitleRemoteWatching(sharerName: string): string {
    const name: string = sharerName.trim().length > 0 ? sharerName : (ShareStrings.isEn() ? 'Participant' : '参会人');
    return ShareStrings.isEn()
      ? `Viewing ${name}'s shared screen`
      : `正在观看 ${name} 的屏幕共享`;
  }

  public static back(): string {
    return ShareStrings.isEn() ? 'Back' : '返回';
  }

  public static close(): string {
    return ShareStrings.isEn() ? 'Close' : '关闭';
  }

  public static statusSharing(): string {
    return ShareStrings.isEn() ? 'Sharing Live' : '正在共享';
  }

  public static statusPaused(): string {
    return ShareStrings.isEn() ? 'Share Paused' : '共享已暂停';
  }

  public static statusStandby(): string {
    return ShareStrings.isEn() ? 'Ready to Share' : '待启动共享';
  }

  public static statusRemoteWatching(): string {
    return ShareStrings.isEn() ? 'Remote Screen' : '远端共享';
  }

  public static protectSheetTitle(): string {
    return ShareStrings.isEn() ? 'Screen Share & Privacy' : '屏幕共享与隐私保护';
  }

  public static protectSheetSubtitle(): string {
    return ShareStrings.isEn()
      ? 'Review security and capture options before sharing your screen'
      : '共享屏幕前可按需调整声音、隐私遮罩与悬浮控制条';
  }

  public static systemAudioTitle(): string {
    return ShareStrings.isEn() ? 'Share System Audio' : '共享设备声音';
  }

  public static systemAudioDesc(): string {
    return ShareStrings.isEn()
      ? 'Broadcast media playback audio alongside your screen'
      : '同步采集系统/媒体播放声音发送给参会成员';
  }

  public static privacyShieldTitle(): string {
    return ShareStrings.isEn() ? 'Privacy Window Shield' : '系统隐私防护遮罩';
  }

  public static privacyShieldDesc(): string {
    return ShareStrings.isEn()
      ? 'Protect sensitive notifications and password dialogs during capture'
      : '开启窗口隐私防护，降低敏感弹窗与密码界面外泄风险';
  }

  public static callProtectionTitle(): string {
    return ShareStrings.isEn() ? 'Incoming Call Do-Not-Disturb' : '共享期间来电保护';
  }

  public static callProtectionDesc(): string {
    return ShareStrings.isEn()
      ? 'Keep incoming call alerts silent from captured frames'
      : '共享屏幕时抑制来电全屏打断，仅保留静默横幅提示';
  }

  public static floatingBarTitle(): string {
    return ShareStrings.isEn() ? 'Floating Share Toolbar' : '共享悬浮控制条';
  }

  public static floatingBarDesc(): string {
    return ShareStrings.isEn()
      ? 'Show draggable mini bar for pause, audio, annotation and stop'
      : '显示可拖动悬浮条，随时暂停、标注、切换声音或停止共享';
  }

  public static floatingPermissionHint(): string {
    return ShareStrings.isEn() ? 'Check Floating Window Capability' : '检查悬浮控制能力';
  }

  public static floatingPermissionChecked(): string {
    return ShareStrings.isEn()
      ? 'In-app overlay and SubWindow annotation ready'
      : '应用内悬浮条与 SubWindow 批注能力已就绪';
  }

  public static qualityPresetTitle(): string {
    return ShareStrings.isEn() ? 'Quality Preference' : '共享画质偏好';
  }

  public static qualitySmooth(): string {
    return ShareStrings.isEn() ? 'Smooth (30fps)' : '流畅优先 (30fps)';
  }

  public static qualityClarity(): string {
    return ShareStrings.isEn() ? 'Clarity HD' : '高清画质优先';
  }

  public static skipPromptLabel(): string {
    return ShareStrings.isEn()
      ? 'Do not show this checklist next time'
      : '下次直接开始共享，不再弹出此保护确认';
  }

  public static startSharing(): string {
    return ShareStrings.isEn() ? 'Start Screen Share' : '开始共享屏幕';
  }

  public static activeSheetTitle(): string {
    return ShareStrings.isEn() ? 'Active Screen Share' : '当前屏幕共享控制';
  }

  public static pauseShare(): string {
    return ShareStrings.isEn() ? 'Pause Share' : '暂停共享';
  }

  public static resumeShare(): string {
    return ShareStrings.isEn() ? 'Resume Share' : '恢复共享';
  }

  public static startAnnotation(): string {
    return ShareStrings.isEn() ? 'Annotate Screen' : '开启屏幕批注';
  }

  public static stopAnnotation(): string {
    return ShareStrings.isEn() ? 'Close Annotation' : '关闭批注';
  }

  public static openConsole(): string {
    return ShareStrings.isEn() ? 'Open Share Console' : '打开完整共享控制台';
  }

  public static stopSharing(): string {
    return ShareStrings.isEn() ? 'Stop Sharing' : '停止共享';
  }

  public static audioOnShort(): string {
    return ShareStrings.isEn() ? 'Audio On' : '声音已开';
  }

  public static audioOffShort(): string {
    return ShareStrings.isEn() ? 'Audio Off' : '声音已关';
  }

  public static privacyOnShort(): string {
    return ShareStrings.isEn() ? 'Privacy On' : '隐私已开';
  }

  public static collapse(): string {
    return ShareStrings.isEn() ? 'Collapse' : '收起';
  }

  public static expand(): string {
    return ShareStrings.isEn() ? 'Sharing' : '共享中';
  }

  public static rotateViewport(): string {
    return ShareStrings.isEn() ? 'Rotate' : '旋转';
  }

  public static resetZoom(): string {
    return ShareStrings.isEn() ? '1.0x Reset' : '重置缩放';
  }

  public static remoteControlTitle(): string {
    return ShareStrings.isEn() ? 'Remote Control' : '远程控制';
  }

  public static remoteControlActive(): string {
    return ShareStrings.isEn()
      ? 'Control Active — tap or drag on screen to operate remotely'
      : '远程控制已激活 — 点击或滑动画面即可远端操控';
  }

  public static remoteControlIdle(): string {
    return ShareStrings.isEn()
      ? 'Pinch to zoom · Double-tap to reset · Enable control to send pointer input'
      : '双指缩放画面 · 双击还原比例 · 开启控制后可发送点击与滚动事件';
  }

  public static requestRemoteControl(): string {
    return ShareStrings.isEn() ? 'Request Control' : '请求远程控制';
  }

  public static releaseRemoteControl(): string {
    return ShareStrings.isEn() ? 'Release Control' : '释放远程控制';
  }

  public static sendTextPlaceholder(): string {
    return ShareStrings.isEn() ? 'Send remote key text...' : '发送远端文本输入...';
  }

  public static sendKeyText(): string {
    return ShareStrings.isEn() ? 'Send' : '发送';
  }

  public static wirelessTipsTitle(): string {
    return ShareStrings.isEn() ? 'HarmonyOS Screen Capture Notice' : '鸿蒙系统屏幕采集说明';
  }

  public static wirelessTipsBody(): string {
    return ShareStrings.isEn()
      ? 'System audio capture and privacy mask stay bound to the meeting continuous task while sharing is active.'
      : '共享期间将保持会议长时后台任务与音视频路由稳定；开启隐私遮罩可防止敏感页面被录屏采集。';
  }

  public static modeWatchRemote(): string {
    return ShareStrings.isEn() ? 'Remote Screen' : '观看远端共享';
  }

  public static modeLocalConsole(): string {
    return ShareStrings.isEn() ? 'Local Console' : '本地共享控制台';
  }

  public static sourceSectionTitle(): string {
    return ShareStrings.isEn() ? 'Share Source' : '选择共享内容源';
  }

  public static sourceScreenTitle(): string {
    return ShareStrings.isEn() ? 'Screen or App Window' : '共享屏幕或应用';
  }

  public static sourceScreenDesc(): string {
    return ShareStrings.isEn()
      ? 'Share entire display or choose a specific app window'
      : '采集整个屏幕或通过系统选择器指定应用窗口';
  }

  public static sourceDocTitle(): string {
    return ShareStrings.isEn() ? 'File / Document' : '文档 / 图片';
  }

  public static sourceDocDesc(): string {
    return ShareStrings.isEn() ? 'Open file in PreviewKit and share' : '选取 PDF / 图片打开预览后共享';
  }

  public static sourceDocPicked(name: string): string {
    return ShareStrings.isEn() ? `Ready: ${name}` : `已就绪：${name}`;
  }

  public static sourceBoardTitle(): string {
    return ShareStrings.isEn() ? 'Whiteboard' : '互动白板';
  }

  public static sourceBoardDesc(): string {
    return ShareStrings.isEn() ? 'Launch synced vector whiteboard' : '切换并广播多人协作矢量白板';
  }

  public static qosCardTitle(): string {
    return ShareStrings.isEn() ? 'Live Share Telemetry' : '实时共享码率与性能统计';
  }

  public static qosStatLine(res: string, fps: number, kbps: number, rtt: number): string {
    return `${res} · ${fps} fps · ${kbps} kbps · ${rtt} ms RTT`;
  }

  public static switchShareSource(): string {
    return ShareStrings.isEn() ? 'Switch Window / Screen' : '切换共享窗口/屏幕';
  }

  public static remoteShareEndedBadge(): string {
    return ShareStrings.isEn() ? 'Ended' : '已结束';
  }

  public static remoteShareEndedTitle(): string {
    return ShareStrings.isEn() ? 'Screen Sharing Ended' : '远端共享已结束';
  }

  public static remoteShareEndedDesc(): string {
    return ShareStrings.isEn()
      ? 'The presenter has stopped sharing. Return to the local console or wait for the next share.'
      : '主讲人已停止共享屏幕，您可以返回本地共享控制台或等待下一次共享。';
  }

  public static watchTabEmptyTitle(): string {
    return ShareStrings.isEn() ? 'No Active Screen Share' : '暂无远端屏幕共享';
  }

  public static watchTabEmptyDesc(): string {
    return ShareStrings.isEn()
      ? 'Shared content from meeting participants will appear here automatically.'
      : '参会成员发起共享后，画面将自动呈现在此区域。';
  }

  public static returnLocalConsole(): string {
    return ShareStrings.isEn() ? 'Back to Local Console' : '返回本地控制台';
  }
}
