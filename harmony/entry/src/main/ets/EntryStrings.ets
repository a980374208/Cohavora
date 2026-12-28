// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

export class EntryStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() !== 'zh';
  }

  public static appName(): string {
    return 'Cohavora';
  }

  public static splashSubtitle(): string {
    return AppStrings.getOr('entry.splashSubtitle', '统一实时音视频协作引擎', 'Unified Real-Time Collaboration');
  }

  public static tabHome(): string {
    return AppStrings.getOr('entry.tabHome', '会议', 'Meetings');
  }

  public static tabContacts(): string {
    return AppStrings.getOr('entry.tabContacts', '通讯录', 'Contacts');
  }

  public static tabMeeting(): string {
    return AppStrings.getOr('entry.tabMeeting', '会中', 'In Meeting');
  }

  public static tabSettings(): string {
    return AppStrings.getOr('entry.tabSettings', '设置', 'Settings');
  }

  public static startQuickMeeting(): string {
    return AppStrings.getOr('entry.startQuickMeeting', '发起快速会议', 'Start Quick Meeting');
  }

  public static passwordUpdateFailed(): string {
    return AppStrings.getOr('entry.passwordUpdateFailed', '修改登录密码失败', 'Failed to update login password');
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
    return AppStrings.getOr('entry.callConnecting', '正在接通通话...', 'Connecting call...');
  }

  public static callConnected(): string {
    return AppStrings.getOr('entry.callConnected', '1v1 通话中', '1v1 Call Connected');
  }

  public static accept(): string {
    return AppStrings.getOr('entry.accept', '接听', 'Accept');
  }

  public static decline(): string {
    return AppStrings.getOr('entry.decline', '拒绝', 'Decline');
  }

  public static hangup(): string {
    return AppStrings.getOr('entry.hangup', '挂断', 'Hang Up');
  }

  public static cancelCall(): string {
    return AppStrings.getOr('entry.cancelCall', '取消呼叫', 'Cancel');
  }

  public static callRejectedByPeer(): string {
    return AppStrings.getOr('entry.callRejectedByPeer', '对方已拒绝通话', 'Call declined by peer');
  }

  public static callPeerBusy(): string {
    return AppStrings.getOr('entry.callPeerBusy', '对方正在通话中', 'Peer is busy');
  }

  public static callCancelled(): string {
    return AppStrings.getOr('entry.callCancelled', '通话已取消', 'Call cancelled');
  }

  public static callTimeoutNoAnswer(): string {
    return AppStrings.getOr('entry.callTimeoutNoAnswer', '对方暂时无人接听', 'No answer');
  }

  public static callIncomingTimeout(): string {
    return AppStrings.getOr('entry.callIncomingTimeout', '来电已超时未接', 'Missed incoming call');
  }

  public static callBlockedInMeeting(): string {
    return AppStrings.getOr('entry.callBlockedInMeeting', '当前已在会议中，请先结束当前会议', 'Already in a meeting, please leave first');
  }

  public static callBlockedBusy(): string {
    return AppStrings.getOr('entry.callBlockedBusy', '当前有进行中的呼叫，请先结束', 'Another call is in progress');
  }

  public static callStartFailed(): string {
    return AppStrings.getOr('entry.callStartFailed', '发起呼叫失败', 'Failed to start call');
  }

  public static callAcceptFailed(): string {
    return AppStrings.getOr('entry.callAcceptFailed', '接听通话失败', 'Failed to accept call');
  }

  public static callMic(): string {
    return AppStrings.getOr('entry.callMic', '麦克风', 'Mic');
  }

  public static callSpeaker(): string {
    return AppStrings.getOr('entry.callSpeaker', '扬声器', 'Speaker');
  }

  public static callCamera(): string {
    return AppStrings.getOr('entry.callCamera', '摄像头', 'Camera');
  }

  public static notifyAccept(): string {
    return AppStrings.getOr('entry.notifyAccept', '接听', 'Accept');
  }

  public static notifyDecline(): string {
    return AppStrings.getOr('entry.notifyDecline', '拒绝', 'Decline');
  }

  public static notifyIncomingCallBody(name: string, isVideo: boolean): string {
    const mode: string = isVideo
      ? (AppStrings.getOr('entry.notifyIncomingCallBody', '视频通话', 'Video Call'))
      : (AppStrings.getOr('entry.notifyIncomingCallBody_1', '语音通话', 'Voice Call'));
    return AppStrings.formatOr('entry.notifyIncomingCallBody_tpl0', '{0} 发起{1}', '{0} · {1}', name, mode);
  }

  public static updateAvailableTitle(): string {
    return AppStrings.getOr('entry.updateAvailableTitle', '发现新版本', 'New Version Available');
  }

  public static updateForceBadge(): string {
    return AppStrings.getOr('entry.updateForceBadge', '强制更新', 'Required Update');
  }

  public static updateLater(): string {
    return AppStrings.getOr('entry.updateLater', '稍后再说', 'Later');
  }

  public static updateDownload(): string {
    return AppStrings.getOr('entry.updateDownload', '下载安装包', 'Download Package');
  }

  public static updateDownloading(pct: number): string {
    return AppStrings.formatOr('entry.updateDownloading_tpl0', '正在下载 {0}%', 'Downloading {0}%', pct);
  }

  public static updateReadyInstall(): string {
    return AppStrings.getOr('entry.updateReadyInstall', '导出并安装更新', 'Save / Install Update');
  }

  public static updateCancel(): string {
    return AppStrings.getOr('entry.updateCancel', '取消下载', 'Cancel');
  }

  public static updateUpToDate(): string {
    return AppStrings.getOr('entry.updateUpToDate', '当前已是最新版本', 'You are up to date');
  }

  public static guestPrefix(): string {
    return AppStrings.getOr('entry.guestPrefix', '访客-', 'Guest-');
  }

  public static guestAuthRequired(): string {
    return AppStrings.getOr('entry.guestAuthRequired', '请先登录或注册正式账号后再加入会议。', 'Please sign in or register an account before joining.');
  }

  public static guestScheduleBlocked(): string {
    return AppStrings.getOr('entry.guestScheduleBlocked', '访客模式支持加入会议与发起快速会议，预约会议请登录正式账号。', 'Guest sessions can join meetings or start Quick Meetings. Sign in with an account to schedule.');
  }

  public static guestOfflineQuickMeetingBlocked(): string {
    return AppStrings.getOr('entry.guestOfflineQuickMeetingBlocked', '业务服务器未连接（离线直连访客模式），请使用「加入会议 > 高级 LiveKit 直连（URL + Token）」，或联网后重新登录。', 'Business server offline: use Join Meeting > Advanced LiveKit Connection (URL + Token), or reconnect and sign in again.');
  }

  public static guestOfflineDirectModeInfo(): string {
    return AppStrings.getOr('entry.guestOfflineDirectModeInfo', '业务服务器不可达，已进入离线直连访客模式（可使用 LiveKit URL + Token 直连入会）。', 'Business server unreachable; entered offline guest mode (direct LiveKit URL + Token join available).');
  }

  public static biometricPromptTitle(): string {
    return AppStrings.getOr('entry.biometricPromptTitle', '生物识别解锁登录', 'Unlock Saved Session');
  }

  public static biometricEnrollTitle(): string {
    return AppStrings.getOr('entry.biometricEnrollTitle', '开启指纹 / 面容快捷登录？', 'Enable Biometric Quick Sign-In?');
  }

  public static biometricEnrollBody(): string {
    return AppStrings.getOr('entry.biometricEnrollBody', '开启后可通过本机生物识别快速解锁账号，凭证受硬件密钥库保护；你也可以随时在安全设置中开关。', 'Unlock your account quickly using device biometrics. Credentials stay protected by the hardware keystore, and you can toggle this anytime in Security Settings.');
  }

  public static biometricEnrollConfirm(): string {
    return AppStrings.getOr('entry.biometricEnrollConfirm', '立即开启', 'Enable Now');
  }

  public static biometricEnrollLater(): string {
    return AppStrings.getOr('entry.biometricEnrollLater', '暂不开启', 'Not Now');
  }

  public static biometricEnabledToast(): string {
    return AppStrings.getOr('entry.biometricEnabledToast', '已开启指纹 / 面容登录', 'Biometric quick sign-in enabled');
  }

  public static biometricDisabledToast(): string {
    return AppStrings.getOr('entry.biometricDisabledToast', '已关闭指纹 / 面容登录', 'Biometric quick sign-in disabled');
  }

  public static biometricEnableVerifyTitle(): string {
    return AppStrings.getOr('entry.biometricEnableVerifyTitle', '验证身份以开启指纹 / 面容登录', 'Verify identity to enable biometric sign-in');
  }

  public static biometricUnavailableToast(): string {
    return AppStrings.getOr('entry.biometricUnavailableToast', '当前设备尚未录入指纹或面容，请先在系统设置中录入', 'No fingerprint or face enrolled on this device.');
  }

  public static biometricInvalidatedBanner(): string {
    return AppStrings.getOr('entry.biometricInvalidatedBanner', '未检测到系统指纹或面容，已停用快捷登录，请输入密码登录', 'No system fingerprint or face detected. Quick sign-in has been disabled; please sign in with your password.');
  }

  public static biometricLockedKeepInfo(): string {
    return AppStrings.getOr('entry.biometricLockedKeepInfo', '已锁定退出并保留指纹 / 面容快捷登录', 'Signed out and kept biometric quick sign-in');
  }

  public static shareNotificationTitle(): string {
    return AppStrings.getOr('entry.shareNotificationTitle', '正在共享屏幕', 'Screen Sharing Active');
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
    return AppStrings.getOr('entry.shareReturn', '返回会议', 'Return');
  }

  public static shareAudioBtn(on: boolean): string {
    if (EntryStrings.isEn()) {
      return on ? 'Mute Audio' : 'Share Audio';
    }
    return on ? '关系统音' : '开系统音';
  }

  public static shareStopBtn(): string {
    return AppStrings.getOr('entry.shareStopBtn', '停止共享', 'Stop Share');
  }

  public static disconnectNoticeTitle(): string {
    return AppStrings.getOr('entry.disconnectNoticeTitle', '会议连接已断开', 'Disconnected from Meeting');
  }

  public static disconnectNoticeConfirm(): string {
    return AppStrings.getOr('entry.disconnectNoticeConfirm', '知道了', 'Got It');
  }

  public static updateBlockedInMeeting(): string {
    return AppStrings.getOr('entry.updateBlockedInMeeting', '当前处于会议或通话中，请先结束后再安装更新', 'Leave the active meeting or call before installing an update.');
  }

  public static updateHapExportedHint(): string {
    return AppStrings.getOr('entry.updateHapExportedHint', '已完成验签并导出安装包，请在文件管理中打开完成安装', 'Verified update package exported. Open it from Files to complete installation.');
  }

  public static diagnosticsExported(): string {
    return AppStrings.getOr('entry.diagnosticsExported', '脱敏诊断报告已导出', 'Redacted diagnostics report exported');
  }

  public static diagnosticsSavedCacheFallback(): string {
    return AppStrings.getOr('entry.diagnosticsSavedCacheFallback', '脱敏诊断报告已保存至本地缓存并复制到剪贴板', 'Redacted diagnostics saved to local cache and copied to clipboard');
  }

  public static pipParticipantLabel(name: string, isLocal: boolean): string {
    const trimmed: string = name.trim();
    const base: string = trimmed.length > 0 ? trimmed : EntryStrings.appName();
    if (!isLocal) {
      return base;
    }
    return AppStrings.formatOr('entry.pipParticipantLabel_tpl0', '{0} (我)', '{0} (You)', base);
  }

  public static pipStatusCameraOff(): string {
    return AppStrings.getOr('entry.pipStatusCameraOff', '摄像头已关闭', 'Camera off');
  }

  public static pipStatusVoiceOnly(): string {
    return AppStrings.getOr('entry.pipStatusVoiceOnly', '仅语音模式', 'Voice only');
  }

  public static pipStatusSpeaking(): string {
    return AppStrings.getOr('entry.pipStatusSpeaking', '正在发言', 'Speaking');
  }

  public static pipStatusSharing(): string {
    return AppStrings.getOr('entry.pipStatusSharing', '正在共享屏幕', 'Sharing screen');
  }

  public static pipStatusConnectingVideo(): string {
    return AppStrings.getOr('entry.pipStatusConnectingVideo', '画面加载中...', 'Loading video...');
  }
}
