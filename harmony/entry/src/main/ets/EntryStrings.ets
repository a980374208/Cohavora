// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class EntryStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() === 'en';
  }

  public static appName(): string {
    return 'Cohavora';
  }

  public static splashSubtitle(): string {
    return EntryStrings.isEn() ? 'Unified Real-Time Collaboration' : '统一实时音视频协作引擎';
  }

  public static tabHome(): string {
    return EntryStrings.isEn() ? 'Home' : '首页';
  }

  public static tabContacts(): string {
    return EntryStrings.isEn() ? 'Contacts' : '通讯录';
  }

  public static tabMeeting(): string {
    return EntryStrings.isEn() ? 'Meeting' : '会议';
  }

  public static tabSettings(): string {
    return EntryStrings.isEn() ? 'Settings' : '设置';
  }

  public static meetingLobbyTitle(): string {
    return EntryStrings.isEn() ? 'Ready to Collaborate' : '随时开启高效会议';
  }

  public static meetingLobbyDesc(): string {
    return EntryStrings.isEn()
      ? 'Start an instant room, join by meeting number, or share your screen wirelessly.'
      : '发起即时会议、输入会议号入会，或快速进入无线屏幕共享。';
  }

  public static startQuickMeeting(): string {
    return EntryStrings.isEn() ? 'Start Quick Meeting' : '发起快速会议';
  }

  public static goToHomeJoin(): string {
    return EntryStrings.isEn() ? 'Join or Schedule' : '前往首页加入或预约';
  }

  public static openShareConsole(): string {
    return EntryStrings.isEn() ? 'Wireless Share Console' : '无线屏幕共享';
  }

  public static incomingCallTitle(isVideo: boolean): string {
    if (EntryStrings.isEn()) {
      return isVideo ? 'Incoming Video Call' : 'Incoming Voice Call';
    }
    return isVideo ? '邀请你进行视频通话' : '邀请你进行语音通话';
  }

  public static outgoingCallStatus(isVideo: boolean): string {
    if (EntryStrings.isEn()) {
      return isVideo ? 'Calling (Video)...' : 'Calling (Voice)...';
    }
    return isVideo ? '正在发起视频通话...' : '正在发起语音通话...';
  }

  public static callConnecting(): string {
    return EntryStrings.isEn() ? 'Connecting call...' : '正在接通通话...';
  }

  public static callConnected(): string {
    return EntryStrings.isEn() ? '1v1 Call Connected' : '1v1 通话中';
  }

  public static accept(): string {
    return EntryStrings.isEn() ? 'Accept' : '接听';
  }

  public static decline(): string {
    return EntryStrings.isEn() ? 'Decline' : '拒绝';
  }

  public static hangup(): string {
    return EntryStrings.isEn() ? 'Hang Up' : '挂断';
  }

  public static cancelCall(): string {
    return EntryStrings.isEn() ? 'Cancel' : '取消呼叫';
  }

  public static callMic(): string {
    return EntryStrings.isEn() ? 'Mic' : '麦克风';
  }

  public static callSpeaker(): string {
    return EntryStrings.isEn() ? 'Speaker' : '扬声器';
  }

  public static callCamera(): string {
    return EntryStrings.isEn() ? 'Camera' : '摄像头';
  }

  public static notifyAccept(): string {
    return EntryStrings.isEn() ? 'Accept' : '接听';
  }

  public static notifyDecline(): string {
    return EntryStrings.isEn() ? 'Decline' : '拒绝';
  }

  public static notifyIncomingCallBody(name: string, isVideo: boolean): string {
    const mode: string = isVideo
      ? (EntryStrings.isEn() ? 'Video Call' : '视频通话')
      : (EntryStrings.isEn() ? 'Voice Call' : '语音通话');
    return EntryStrings.isEn() ? `${name} · ${mode}` : `${name} 发起${mode}`;
  }

  public static updateAvailableTitle(): string {
    return EntryStrings.isEn() ? 'New Version Available' : '发现新版本';
  }

  public static updateForceBadge(): string {
    return EntryStrings.isEn() ? 'Required Update' : '强制更新';
  }

  public static updateLater(): string {
    return EntryStrings.isEn() ? 'Later' : '稍后再说';
  }

  public static updateDownload(): string {
    return EntryStrings.isEn() ? 'Download Package' : '下载安装包';
  }

  public static updateDownloading(pct: number): string {
    return EntryStrings.isEn() ? `Downloading ${pct}%` : `正在下载 ${pct}%`;
  }

  public static updateReadyInstall(): string {
    return EntryStrings.isEn() ? 'Save / Install Update' : '导出并安装更新';
  }

  public static updateCancel(): string {
    return EntryStrings.isEn() ? 'Cancel' : '取消下载';
  }

  public static updateUpToDate(): string {
    return EntryStrings.isEn() ? 'You are up to date' : '当前已是最新版本';
  }

  public static guestPrefix(): string {
    return EntryStrings.isEn() ? 'Guest-' : '访客-';
  }

  public static guestAuthRequired(): string {
    return EntryStrings.isEn()
      ? 'Please sign in or register an account before joining.'
      : '请先登录或注册正式账号后再加入会议。';
  }

  public static biometricPromptTitle(): string {
    return EntryStrings.isEn() ? 'Unlock Saved Session' : '生物识别解锁登录';
  }

  public static shareNotificationTitle(): string {
    return EntryStrings.isEn() ? 'Screen Sharing Active' : '正在共享屏幕';
  }

  public static shareNotificationBody(elapsedText: string, systemAudioOn: boolean): string {
    if (EntryStrings.isEn()) {
      return systemAudioOn
        ? `Elapsed ${elapsedText} · System Audio On`
        : `Elapsed ${elapsedText} · System Audio Off`;
    }
    return systemAudioOn
      ? `已共享 ${elapsedText} · 共享系统音开`
      : `已共享 ${elapsedText} · 共享系统音关`;
  }

  public static shareReturn(): string {
    return EntryStrings.isEn() ? 'Return' : '返回会议';
  }

  public static shareAudioBtn(on: boolean): string {
    if (EntryStrings.isEn()) {
      return on ? 'Mute Audio' : 'Share Audio';
    }
    return on ? '关系统音' : '开系统音';
  }

  public static shareStopBtn(): string {
    return EntryStrings.isEn() ? 'Stop Share' : '停止共享';
  }

  public static disconnectNoticeTitle(): string {
    return EntryStrings.isEn() ? 'Disconnected from Meeting' : '会议连接已断开';
  }

  public static disconnectNoticeConfirm(): string {
    return EntryStrings.isEn() ? 'Got It' : '知道了';
  }
}
