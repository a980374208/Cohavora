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
    return EntryStrings.isEn() ? 'Meetings' : '会议';
  }

  public static tabContacts(): string {
    return EntryStrings.isEn() ? 'Contacts' : '通讯录';
  }

  public static tabMeeting(): string {
    return EntryStrings.isEn() ? 'In Meeting' : '会中';
  }

  public static tabSettings(): string {
    return EntryStrings.isEn() ? 'Settings' : '设置';
  }

  public static startQuickMeeting(): string {
    return EntryStrings.isEn() ? 'Start Quick Meeting' : '发起快速会议';
  }

  public static passwordUpdateFailed(): string {
    return EntryStrings.isEn() ? 'Failed to update login password' : '修改登录密码失败';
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

  public static callRejectedByPeer(): string {
    return EntryStrings.isEn() ? 'Call declined by peer' : '对方已拒绝通话';
  }

  public static callPeerBusy(): string {
    return EntryStrings.isEn() ? 'Peer is busy' : '对方正在通话中';
  }

  public static callCancelled(): string {
    return EntryStrings.isEn() ? 'Call cancelled' : '通话已取消';
  }

  public static callTimeoutNoAnswer(): string {
    return EntryStrings.isEn() ? 'No answer' : '对方暂时无人接听';
  }

  public static callIncomingTimeout(): string {
    return EntryStrings.isEn() ? 'Missed incoming call' : '来电已超时未接';
  }

  public static callBlockedInMeeting(): string {
    return EntryStrings.isEn()
      ? 'Already in a meeting, please leave first'
      : '当前已在会议中，请先结束当前会议';
  }

  public static callBlockedBusy(): string {
    return EntryStrings.isEn() ? 'Another call is in progress' : '当前有进行中的呼叫，请先结束';
  }

  public static callStartFailed(): string {
    return EntryStrings.isEn() ? 'Failed to start call' : '发起呼叫失败';
  }

  public static callAcceptFailed(): string {
    return EntryStrings.isEn() ? 'Failed to accept call' : '接听通话失败';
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

  public static biometricEnrollTitle(): string {
    return EntryStrings.isEn() ? 'Enable Biometric Quick Sign-In?' : '开启指纹 / 面容快捷登录？';
  }

  public static biometricEnrollBody(): string {
    return EntryStrings.isEn()
      ? 'Unlock your account quickly using device biometrics. Credentials stay protected by the hardware keystore, and you can toggle this anytime in Security Settings.'
      : '开启后可通过本机生物识别快速解锁账号，凭证受硬件密钥库保护；你也可以随时在安全设置中开关。';
  }

  public static biometricEnrollConfirm(): string {
    return EntryStrings.isEn() ? 'Enable Now' : '立即开启';
  }

  public static biometricEnrollLater(): string {
    return EntryStrings.isEn() ? 'Not Now' : '暂不开启';
  }

  public static biometricEnabledToast(): string {
    return EntryStrings.isEn() ? 'Biometric quick sign-in enabled' : '已开启指纹 / 面容登录';
  }

  public static biometricDisabledToast(): string {
    return EntryStrings.isEn() ? 'Biometric quick sign-in disabled' : '已关闭指纹 / 面容登录';
  }

  public static biometricEnableVerifyTitle(): string {
    return EntryStrings.isEn() ? 'Verify identity to enable biometric sign-in' : '验证身份以开启指纹 / 面容登录';
  }

  public static biometricUnavailableToast(): string {
    return EntryStrings.isEn()
      ? 'No fingerprint or face enrolled on this device.'
      : '当前设备尚未录入指纹或面容，请先在系统设置中录入';
  }

  public static biometricInvalidatedBanner(): string {
    return EntryStrings.isEn()
      ? 'No system fingerprint or face detected. Quick sign-in has been disabled; please sign in with your password.'
      : '未检测到系统指纹或面容，已停用快捷登录，请输入密码登录';
  }

  public static biometricLockedKeepInfo(): string {
    return EntryStrings.isEn()
      ? 'Signed out and kept biometric quick sign-in'
      : '已锁定退出并保留指纹 / 面容快捷登录';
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

  public static updateBlockedInMeeting(): string {
    return EntryStrings.isEn()
      ? 'Leave the active meeting or call before installing an update.'
      : '当前处于会议或通话中，请先结束后再安装更新';
  }

  public static updateHapExportedHint(): string {
    return EntryStrings.isEn()
      ? 'Verified update package exported. Open it from Files to complete installation.'
      : '已完成验签并导出安装包，请在文件管理中打开完成安装';
  }

  public static diagnosticsExported(): string {
    return EntryStrings.isEn()
      ? 'Redacted diagnostics report exported'
      : '脱敏诊断报告已导出';
  }

  public static diagnosticsSavedCacheFallback(): string {
    return EntryStrings.isEn()
      ? 'Redacted diagnostics saved to local cache and copied to clipboard'
      : '脱敏诊断报告已保存至本地缓存并复制到剪贴板';
  }

  public static pipParticipantLabel(name: string, isLocal: boolean): string {
    const trimmed: string = name.trim();
    const base: string = trimmed.length > 0 ? trimmed : EntryStrings.appName();
    if (!isLocal) {
      return base;
    }
    return EntryStrings.isEn() ? `${base} (You)` : `${base} (我)`;
  }

  public static pipStatusCameraOff(): string {
    return EntryStrings.isEn() ? 'Camera off' : '摄像头已关闭';
  }

  public static pipStatusVoiceOnly(): string {
    return EntryStrings.isEn() ? 'Voice only' : '仅语音模式';
  }

  public static pipStatusSpeaking(): string {
    return EntryStrings.isEn() ? 'Speaking' : '正在发言';
  }

  public static pipStatusSharing(): string {
    return EntryStrings.isEn() ? 'Sharing screen' : '正在共享屏幕';
  }

  public static pipStatusConnectingVideo(): string {
    return EntryStrings.isEn() ? 'Loading video...' : '画面加载中...';
  }
}
