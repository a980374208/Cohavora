// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';
import { DanmakuOverlayStrings } from './danmaku/DanmakuStageOverlay';
import { PollUiStrings } from './mvd/PollOptionRowDelegate';
import { VideoEffectsSheetStrings } from './effects/VideoEffectsSheet';

const QOS_METRIC_LABELS_ZH: Record<string, string> = {
  'Jitter': '抖动',
  'Up / Down': '上行 / 下行',
  'Video pipeline latency': '视频流水线耗时',
  'Waiting for video samples': '等待视频采样',
  'Capture preprocessing': '采集前处理',
  'Encode': '编码',
  'Send queue (ms/packet)': '发送排队（毫秒/包）',
  'Network (RTT estimate)': '网络（RTT 估算）',
  'Publisher link RTT': '发端链路 RTT',
  'Receive: assembly / jitter buffer': '接收：组帧 / 抖动缓冲',
  'Decode': '解码',
  'Render: decode to submit': '渲染：解码至提交',
  'Draw and submit': '绘制与提交',
  'Room audio playout': '房间音频播放缓冲',
  'RTT / Jitter': '往返延迟 / 抖动',
  'Packet Loss': '丢包率',
  'Bitrate (Up / Down)': '码率（上行 / 下行）',
  'Available BWE': '可用上行带宽',
  'Transport / Samples': '传输协议 / 采样点',
  'Send Video': '发送视频',
  'Recv Video': '接收视频',
  'Encoder': '编码器',
  'Decoder': '解码器',
  'Freezes / Dropped': '卡顿 / 丢帧',
  'Quality Limit': '画质限制',
  'Audio Codec': '音频编解码器',
  'Audio Route': '音频路由',
  'Jitter Buffer': '抖动缓冲',
  'PLC Concealment Rate': '音频丢包补偿率',
  'Concealed / Total': '丢包补偿 / 总采样',
  'Rx / Tx Packets': '收包 / 发包',
  'Peer Connections': '活跃连接 / 总连接',
  'Crash / Fault Records': '崩溃 / 故障记录',
  'Meeting ID': '会议 ID',
};

export class MeetingStrings {
  private static isEn(): boolean {
    return AppStrings.currentLanguageCode() !== 'zh';
  }

  public static noMeetingTitle(): string {
    return AppStrings.getOr('meeting.noMeetingTitle', '当前暂无进行中会议', 'No Active Meeting');
  }

  public static leave(): string {
    return AppStrings.getOr('meeting.leave', '离开', 'Leave');
  }

  public static mic(): string {
    return AppStrings.getOr('meeting.mic', '麦克风', 'Mic');
  }

  public static unmuted(): string {
    return AppStrings.getOr('meeting.unmuted', '解除静音', 'Mic On');
  }

  public static muted(): string {
    return AppStrings.getOr('meeting.muted', '静音', 'Muted');
  }

  public static speaker(): string {
    return AppStrings.getOr('meeting.speaker', '扬声器', 'Audio');
  }

  public static camera(): string {
    return AppStrings.getOr('meeting.camera', '摄像头', 'Video');
  }

  public static share(): string {
    return AppStrings.getOr('meeting.share', '共享屏幕', 'Share');
  }

  public static sharing(): string {
    return AppStrings.getOr('meeting.sharing', '共享中', 'Sharing');
  }

  public static whiteboard(): string {
    return AppStrings.getOr('meeting.whiteboard', '白板', 'Board');
  }

  public static chat(): string {
    return AppStrings.getOr('meeting.chat', '聊天', 'Chat');
  }

  public static more(): string {
    return AppStrings.getOr('meeting.more', '更多', 'More');
  }

  public static participantsCount(count: number): string {
    return AppStrings.formatOr('meeting.participantsCount_tpl0', '{0} 人参会', '{0} in room', count);
  }

  public static reconnecting(attempt: number): string {
    return AppStrings.formatOr('meeting.reconnecting_tpl0', '网络重连中 ({0})...', 'Reconnecting ({0})...', attempt);
  }

  public static meetingConnecting(): string {
    return AppStrings.getOr('meeting.meetingConnecting', '正在连接', 'Connecting');
  }

  public static audioOutputChanged(label: string): string {
    return AppStrings.formatOr('meeting.audioOutputChanged_tpl0', '音频输出：{0}', 'Audio output: {0}', label);
  }

  public static e2eeActive(): string {
    return AppStrings.getOr('meeting.e2eeActive', '端到端加密', 'E2EE On');
  }

  public static localSharingStageTitle(): string {
    return AppStrings.getOr('meeting.localSharingStageTitle', '你正在共享本地屏幕', 'You are sharing your screen');
  }

  public static localSharePaused(): string {
    return AppStrings.getOr('meeting.localSharePaused', '屏幕共享已暂停', 'Screen share is paused');
  }

  public static remoteShareTitle(name: string): string {
    const label: string = name.trim().length > 0 ? name : (AppStrings.getOr('meeting.remoteShareTitle', '参会成员', 'Participant'));
    return AppStrings.formatOr('meeting.remoteShareTitle_tpl0', '{0} 正在共享屏幕', '{0} is sharing', label);
  }

  public static annotateBtn(): string {
    return AppStrings.getOr('meeting.annotateBtn', '批注', 'Annotate');
  }

  public static shareConsoleBtn(): string {
    return AppStrings.getOr('meeting.shareConsoleBtn', '共享控制台', 'Share Console');
  }

  public static rotateBtn(): string {
    return AppStrings.getOr('meeting.rotateBtn', '旋转', 'Rotate');
  }

  public static moreSheetTitle(): string {
    return AppStrings.getOr('meeting.moreSheetTitle', '更多会中操作', 'More Meeting Actions');
  }

  public static moreRendererSummary(activeSurfaces: number): string {
    return AppStrings.formatOr('meeting.moreRendererSummary_tpl0', 'GLES2 零拷贝就绪 · 绑定画面 {0} 路', 'GLES2 Zero-Copy Ready · {0} bound surfaces', activeSurfaces);
  }

  public static moreRendererFrames(hwFrames: number, cpuFrames: number, droppedFrames: number): string {
    return AppStrings.formatOr('meeting.moreRendererFrames_tpl0', '零拷贝 {0} 帧 · GPU I420 {1} 帧 · 丢弃 {2} 帧', 'Zero-copy {0} frames · GPU I420 {1} frames · Dropped {2}', hwFrames, cpuFrames, droppedFrames);
  }

  public static moreParticipantsTile(count: number): string {
    return AppStrings.formatOr('meeting.moreParticipantsTile_tpl0', '参会人 ({0})', 'Participants ({0})', count);
  }

  public static moreCaptionsTile(visible: boolean): string {
    if (MeetingStrings.isEn()) {
      return visible ? 'Hide Captions' : 'Show Captions';
    }
    return visible ? '隐藏字幕条' : '显示字幕条';
  }

  public static captionBarToast(visible: boolean): string {
    if (MeetingStrings.isEn()) {
      return visible ? 'Caption bar shown' : 'Caption bar hidden';
    }
    return visible ? '已显示字幕条' : '已隐藏字幕条';
  }

  public static moreCopilotTile(): string {
    return AppStrings.getOr('meeting.moreCopilotTile', 'AI 助手与纪要', 'AI Copilot & Minutes');
  }

  public static moreAnnotationTile(): string {
    return AppStrings.getOr('meeting.moreAnnotationTile', '屏幕批注', 'Screen Annotation');
  }

  public static moreRecordingTile(active: boolean, elapsedText: string): string {
    if (MeetingStrings.isEn()) {
      return active ? `Stop Rec ${elapsedText}` : 'Local Recording';
    }
    return active ? `停止录制 ${elapsedText}` : '本地录制';
  }

  public static moreRecordingStatusSummary(paused: boolean, elapsedText: string): string {
    if (MeetingStrings.isEn()) {
      return paused ? `Local recording paused · ${elapsedText}` : `Recording locally · ${elapsedText}`;
    }
    return paused ? `本地录制已暂停 · ${elapsedText}` : `正在本地录制 · ${elapsedText}`;
  }

  public static moreRecordingReadySummary(): string {
    return AppStrings.getOr('meeting.moreRecordingReadySummary', '已完成本地录音，可导出保存 (.wav)', 'Local recording ready to export (.wav)');
  }

  public static moreAudioOutputTile(routeLabel: string): string {
    return AppStrings.formatOr('meeting.moreAudioOutputTile_tpl0', '播放：{0}', 'Audio: {0}', routeLabel);
  }

  public static moreTelemetryTile(): string {
    return AppStrings.getOr('meeting.moreTelemetryTile', '音视频统计', 'A/V Statistics');
  }

  public static moreShareProtectionTile(sharingActive: boolean): string {
    if (MeetingStrings.isEn()) {
      return sharingActive ? 'Share Control' : 'Share Protection';
    }
    return sharingActive ? '共享管理' : '共享保护';
  }

  public static moreVoiceModeTile(active: boolean): string {
    if (MeetingStrings.isEn()) {
      return active ? 'Voice Mode: On' : 'Voice Mode: Off';
    }
    return active ? '语音模式：开' : '语音模式：关';
  }

  public static voiceModeToast(active: boolean): string {
    if (MeetingStrings.isEn()) {
      return active ? 'Voice mode enabled: paused remote camera video' : 'Voice mode disabled: video restored';
    }
    return active
      ? '已开启语音模式：停收他人摄像头流，保留共享屏幕'
      : '已关闭语音模式：恢复参会者视频画面';
  }

  public static moreShareConsoleTile(): string {
    return AppStrings.getOr('meeting.moreShareConsoleTile', '共享观看台', 'Share Console');
  }

  public static morePipTile(): string {
    return AppStrings.getOr('meeting.morePipTile', '画中画', 'Picture-in-Picture');
  }

  public static moreSwitchCameraTile(): string {
    return AppStrings.getOr('meeting.moreSwitchCameraTile', '切换镜头', 'Flip Camera');
  }

  public static moreDtmfTile(): string {
    return AppStrings.getOr('meeting.moreDtmfTile', 'SIP 拨号', 'SIP Dialpad');
  }

  public static moreE2eeRecoverTile(): string {
    return AppStrings.getOr('meeting.moreE2eeRecoverTile', '重输共享密钥', 'Recover Key');
  }

  public static moreSettingsTile(): string {
    return AppStrings.getOr('meeting.moreSettingsTile', '会中设置', 'Meeting Settings');
  }

  public static remoteHandRaised(name: string, count: number): string {
    if (count === 1) return AppStrings.formatOr('meeting.remoteHandRaised_tpl0', '{0} 举手请求发言 · 查看成员', '{0} raised a hand · View participants', name);
    return MeetingStrings.isEn() ? `${count} participants raised a hand · View participants` :
      `${name} 等 ${count} 人举手 · 查看成员`;
  }

  public static handRaisedToast(raised: boolean): string {
    if (MeetingStrings.isEn()) {
      return raised ? 'Hand raised' : 'Hand lowered';
    }
    return raised ? '已举手发言' : '已放下举手';
  }

  public static raisedHandCount(count: number): string {
    return AppStrings.formatOr('meeting.raisedHandCount_tpl0', '{0} 人举手', 'Hands raised: {0}', count);
  }

  public static handRaisedTopBadge(): string {
    return AppStrings.getOr('meeting.handRaisedTopBadge', '已举手', 'Hand Up');
  }

  public static participantsTile(): string {
    return AppStrings.getOr('meeting.participantsTile', '参会成员与会控', 'Participants & Moderation');
  }

  public static audioRouteTile(): string {
    return AppStrings.getOr('meeting.audioRouteTile', '音频输出路由', 'Audio Output Route');
  }

  public static shareProtectionTile(): string {
    return AppStrings.getOr('meeting.shareProtectionTile', '共享隐私与保护设置', 'Share Protection & Privacy');
  }

  public static shareConsoleTile(): string {
    return AppStrings.getOr('meeting.shareConsoleTile', '打开屏幕共享控制台', 'Open Share Console');
  }

  public static switchCameraTile(): string {
    return AppStrings.getOr('meeting.switchCameraTile', '切换前后摄像头', 'Flip Camera');
  }

  public static raiseHandTile(raised: boolean): string {
    if (MeetingStrings.isEn()) {
      return raised ? 'Lower Hand' : 'Raise Hand';
    }
    return raised ? '放下举手' : '举手发言';
  }

  public static recordingTile(active: boolean): string {
    if (MeetingStrings.isEn()) {
      return active ? 'Stop Local Recording' : 'Start Local Recording';
    }
    return active ? '停止本地录制' : '开启本地录制';
  }

  public static voiceModeTile(active: boolean): string {
    if (MeetingStrings.isEn()) {
      return active ? 'Switch to Video Stage' : 'Switch to Voice Mode';
    }
    return active ? '切换回视频视图' : '切换至纯语音模式';
  }

  public static voiceModeBanner(): string {
    return AppStrings.getOr('meeting.voiceModeBanner', '纯语音模式运行中 — 已暂停视频流渲染', 'Voice Only Mode Active — video rendering paused');
  }

  public static minutesTile(): string {
    return AppStrings.getOr('meeting.minutesTile', '实时字幕与 AI 纪要', 'Live Captions & AI Minutes');
  }

  public static e2eeRecoverTile(): string {
    return AppStrings.getOr('meeting.e2eeRecoverTile', '端到端加密密钥恢复', 'Recover E2EE Key');
  }

  public static audioRouteSheetTitle(): string {
    return AppStrings.getOr('meeting.audioRouteSheetTitle', '选择音频输出设备', 'Select Audio Route');
  }

  public static e2eeSheetTitle(): string {
    return AppStrings.getOr('meeting.e2eeSheetTitle', '端到端加密密钥恢复', 'E2EE Key Recovery');
  }

  public static e2eeSheetHint(): string {
    return AppStrings.getOr('meeting.e2eeSheetHint', '输入会议预设口令重新派生媒体帧加密密钥，用于处理重连后的解密校验异常。', 'Enter the shared meeting passphrase to re-derive frame encryption keys.');
  }

  public static e2eeInputPlaceholder(): string {
    return AppStrings.getOr('meeting.e2eeInputPlaceholder', '输入加密口令...', 'Passphrase...');
  }

  public static e2eeSubmit(): string {
    return AppStrings.getOr('meeting.e2eeSubmit', '验证并恢复密钥', 'Apply Recovery Key');
  }

  public static e2eeSuccess(): string {
    return AppStrings.getOr('meeting.e2eeSuccess', '密钥纪元已更新', 'Key epoch refreshed');
  }

  public static e2eeFailed(): string {
    return AppStrings.getOr('meeting.e2eeFailed', '口令不能为空或密钥派生失败', 'Empty or invalid passphrase');
  }

  public static leaveSheetTitle(): string {
    return AppStrings.getOr('meeting.leaveSheetTitle', '离开或结束会议', 'Leave Meeting?');
  }

  public static leaveSheetSubtitle(): string {
    return AppStrings.getOr('meeting.leaveSheetSubtitle', '你可以仅自己退出会议，或作为主持人一键结束全体成员会议。', 'You can leave only yourself or end the room for everyone if you are host.');
  }

  public static leaveOnly(): string {
    return AppStrings.getOr('meeting.leaveOnly', '仅自己离开', 'Leave Only');
  }

  public static endForAll(): string {
    return AppStrings.getOr('meeting.endForAll', '全员结束会议', 'End Meeting for All');
  }

  public static cancel(): string {
    return AppStrings.getOr('meeting.cancel', '取消', 'Cancel');
  }

  public static participantsTitle(): string {
    return AppStrings.getOr('meeting.participantsTitle', '参会成员', 'Participants');
  }

  public static muteAll(): string {
    return AppStrings.getOr('meeting.muteAll', '全体静音', 'Mute All');
  }

  public static unmuteAll(): string {
    return AppStrings.getOr('meeting.unmuteAll', '解除全员静音', 'Unmute All');
  }

  public static hostBadge(): string {
    return AppStrings.getOr('meeting.hostBadge', '主持人', 'Host');
  }

  public static youBadge(): string {
    return AppStrings.getOr('meeting.youBadge', '我', 'You');
  }

  public static handRaisedBadge(): string {
    return AppStrings.getOr('meeting.handRaisedBadge', '举手', 'Hand');
  }

  public static muteOne(): string {
    return AppStrings.getOr('meeting.muteOne', '静音', 'Mute');
  }

  public static spotlightOne(): string {
    return AppStrings.getOr('meeting.spotlightOne', '焦点', 'Spotlight');
  }

  public static removeOne(): string {
    return AppStrings.getOr('meeting.removeOne', '移除', 'Remove');
  }

  public static chatTitle(): string {
    return AppStrings.getOr('meeting.chatTitle', '会议群聊', 'Meeting Chat');
  }

  public static chatCountBadge(count: number): string {
    return AppStrings.formatOr('meeting.chatCountBadge_tpl0', '{0} 条', '{0}', count);
  }

  public static chatCloseBtn(): string {
    return AppStrings.getOr('meeting.chatCloseBtn', '关闭', 'Close');
  }

  public static chatEmpty(): string {
    return AppStrings.getOr('meeting.chatEmpty', '暂无聊天消息，发一条打个招呼吧', 'No messages yet');
  }

  public static chatInputPlaceholder(): string {
    return AppStrings.getOr('meeting.chatInputPlaceholder', '发送消息给参会成员...', 'Send message to room...');
  }

  public static attachFile(): string {
    return AppStrings.getOr('meeting.attachFile', '文件', 'File');
  }

  public static send(): string {
    return AppStrings.getOr('meeting.send', '发送', 'Send');
  }

  public static minutesSheetTitle(): string {
    return AppStrings.getOr('meeting.minutesSheetTitle', '实时转写与 AI 会议纪要', 'Live Captions & AI Minutes');
  }

  public static captionsToggle(enabled: boolean): string {
    if (MeetingStrings.isEn()) {
      return enabled ? 'Captions: ON' : 'Captions: OFF';
    }
    return enabled ? '实时字幕：开启' : '实时字幕：关闭';
  }

  public static generateMinutes(): string {
    return AppStrings.getOr('meeting.generateMinutes', '生成 AI 会议纪要', 'Generate AI Minutes');
  }

  public static generatingMinutes(): string {
    return AppStrings.getOr('meeting.generatingMinutes', '正在总结纪要...', 'Summarizing...');
  }

  public static transcriptsEmpty(): string {
    return AppStrings.getOr('meeting.transcriptsEmpty', '开启实时字幕后，会议发言转写将在此实时滚动呈现', 'Turn on captions to stream live speech segments');
  }

  public static selectedRouteBadge(): string {
    return AppStrings.getOr('meeting.selectedRouteBadge', '当前', 'Active');
  }

  public static privateBadge(): string {
    return AppStrings.getOr('meeting.privateBadge', '私聊', 'Private');
  }

  public static messageRecalled(): string {
    return AppStrings.getOr('meeting.messageRecalled', '该消息已撤回', 'Message recalled');
  }

  public static recallAction(): string {
    return AppStrings.getOr('meeting.recallAction', '撤回', 'Recall');
  }

  public static transferFailedLabel(): string {
    return AppStrings.getOr('meeting.transferFailedLabel', '传输失败', 'Transfer failed');
  }

  public static attachmentOpenBtn(): string {
    return AppStrings.getOr('meeting.attachmentOpenBtn', '预览', 'Preview');
  }

  public static attachmentSaveBtn(): string {
    return AppStrings.getOr('meeting.attachmentSaveBtn', '另存为', 'Save As');
  }

  public static attachmentSavedToast(name: string): string {
    return AppStrings.formatOr('meeting.attachmentSavedToast_tpl0', '已保存：{0}', 'Saved: {0}', name);
  }

  public static layoutLabel(mode: string): string {
    if (mode === 'pip') {
      return AppStrings.getOr('meeting.layoutLabel', '画中画', 'PiP');
    }
    if (mode === 'speaker') {
      return AppStrings.getOr('meeting.layoutLabel_1', '演讲者', 'Speaker');
    }
    return AppStrings.getOr('meeting.layoutLabel_2', '宫格', 'Grid');
  }

  public static manualPipBtn(): string {
    return AppStrings.getOr('meeting.manualPipBtn', '小窗', 'Float');
  }

  public static landscapeBtn(locked: boolean): string {
    if (MeetingStrings.isEn()) {
      return locked ? 'Portrait' : 'Landscape';
    }
    return locked ? '退横屏' : '横屏';
  }

  public static copiedMeetingIdToast(id: string): string {
    return AppStrings.formatOr('meeting.copiedMeetingIdToast_tpl0', '已复制会议号：{0}', 'Copied meeting ID: {0}', id);
  }

  public static recBadgeText(paused: boolean, durText: string): string {
    if (MeetingStrings.isEn()) {
      return paused ? `PAUSED ${durText}` : `REC ${durText}`;
    }
    return paused ? `已暂停 ${durText}` : `录制 ${durText}`;
  }

  public static recordingPauseTile(paused: boolean): string {
    if (MeetingStrings.isEn()) {
      return paused ? 'Resume Recording' : 'Pause Recording';
    }
    return paused ? '继续本地录制' : '暂停本地录制';
  }

  public static exportRecordingTile(): string {
    return AppStrings.getOr('meeting.exportRecordingTile', '导出本地会议录音 (.wav)', 'Export Local Recording (.wav)');
  }

  public static recordingSavedToast(): string {
    return AppStrings.getOr('meeting.recordingSavedToast', '录音已成功导出', 'Recording exported');
  }

  public static noRecordingAvailableToast(): string {
    return AppStrings.getOr('meeting.noRecordingAvailableToast', '暂无可导出的本地录音文件', 'No recorded WAV file available yet');
  }

  public static pinBadge(): string {
    return AppStrings.getOr('meeting.pinBadge', '已固定', 'PIN');
  }

  public static jumpPage(): string {
    return AppStrings.getOr('meeting.jumpPage', '跳转到页', 'Go to page');
  }

  public static pageAction(forward: boolean): string {
    return MeetingStrings.isEn() ? (forward ? 'Next page' : 'Previous page') : (forward ? '下一页' : '上一页');
  }

  public static pageIndicator(page: number, total: number): string {
    return AppStrings.formatOr('meeting.pageIndicator_tpl0', '第 {0}/{1} 页', 'Page {0}/{1}', page, total);
  }

  public static chatEveryoneOption(): string {
    return AppStrings.getOr('meeting.chatEveryoneOption', '所有人', 'Everyone');
  }

  public static chatRecipientPrefix(name: string): string {
    return AppStrings.formatOr('meeting.chatRecipientPrefix_tpl0', '发送给：{0}', 'To: {0}', name);
  }

  public static qosDrawerTitle(): string {
    return AppStrings.getOr('meeting.qosDrawerTitle', '网络质量与媒体遥测', 'Network & Media Telemetry');
  }

  public static qosTabOverview(): string {
    return AppStrings.getOr('meeting.qosTabOverview', '网络', 'Network');
  }

  public static qosTabVideo(): string {
    return AppStrings.getOr('meeting.qosTabVideo', '视频详情', 'Video');
  }

  public static qosTabAudio(): string {
    return AppStrings.getOr('meeting.qosTabAudio', '音频详情', 'Audio');
  }

  public static qosTabDiagnostics(): string {
    return AppStrings.getOr('meeting.qosTabDiagnostics', '渲染与诊断', 'Render / Diagnostics');
  }

  public static qosTabFrameTrace(): string {
    return AppStrings.getOr('meeting.qosTabFrameTrace', '同帧追踪', 'Frame Trace');
  }

  public static ftTitle(): string {
    return AppStrings.getOr('meeting.ftTitle', '同帧抽样追踪', 'Sampled Frame Trace');
  }

  public static ftModeOff(): string {
    return AppStrings.getOr('meeting.ftModeOff', '关闭', 'Off');
  }

  public static ftModeNormal(): string {
    return AppStrings.getOr('meeting.ftModeNormal', '常规 (1 Hz)', 'Normal (1 Hz)');
  }

  public static ftModeDiagnostic(): string {
    return AppStrings.getOr('meeting.ftModeDiagnostic', '诊断 (5 Hz · 30秒)', 'Diag (5 Hz · 30s)');
  }

  public static ftModeDiagRem(seconds: number): string {
    return AppStrings.formatOr('meeting.ftModeDiagRem_tpl0', '诊断 {0}秒', 'Diag {0}s', seconds);
  }

  public static ftRefresh(): string {
    return AppStrings.getOr('meeting.ftRefresh', '刷新', 'Refresh');
  }

  public static ftOffHint(): string {
    return AppStrings.getOr('meeting.ftOffHint', '同帧追踪已关闭，后台零发端抽样与零包尾开销。', 'Frame trace is off. No TX sampling or packet trailers run in the background.');
  }

  public static ftPlatformHint(): string {
    return AppStrings.getOr('meeting.ftPlatformHint', 'HarmonyOS 6.0.0(20) 当前实测至 EGL 提交终点 (T01→T19)；因无系统确认上屏时间戳接口，T20 保持不可用（绝不捏造）。', 'HarmonyOS 6.0.0(20) measures up to EGL submit (T01→T19); without a native display presentation timestamp API, T20 stays unavailable (never fabricated).');
  }

  public static ftGateLabel(): string {
    return AppStrings.getOr('meeting.ftGateLabel', '包尾门控', 'Trailer gate');
  }

  public static ftGateText(gate: string): string {
    if (gate === 'open') {
      return AppStrings.getOr('meeting.ftGateText', '已开启', 'Open');
    }
    if (gate === 'open_sfu_verified') {
      return AppStrings.getOr('meeting.ftGateText_1', '已开启（SFU 已验证）', 'Open (SFU verified)');
    }
    if (gate === 'blocked_no_local_trailer') {
      return AppStrings.getOr('meeting.ftGateText_2', '已阻断：本地包尾未开启', 'Blocked: no local trailer');
    }
    if (gate === 'blocked_no_track_frame_id') {
      return AppStrings.getOr('meeting.ftGateText_3', '已阻断：轨未启用帧标识', 'Blocked: no frame ID');
    }
    if (gate === 'blocked_no_capable_peer') {
      return AppStrings.getOr('meeting.ftGateText_4', '已阻断：无支持的对端', 'Blocked: no capable peer');
    }
    if (gate === 'blocked_mixed_client') {
      return AppStrings.getOr('meeting.ftGateText_5', '已阻断：混部未验证剥离', 'Blocked: mixed clients');
    }
    return AppStrings.getOr('meeting.ftGateText_6', '已禁用', 'Disabled');
  }

  public static ftGateHint(gate: string): string {
    if (gate === 'open') {
      return AppStrings.getOr('meeting.ftGateHint', '包尾门控已开启；抽样帧正在携带跨端帧标识。', 'Trailer gate is open; sampled frames carry cross-peer frame IDs.');
    }
    if (gate === 'open_sfu_verified') {
      return AppStrings.getOr('meeting.ftGateHint_1', '包尾门控已开启（已验证混部 SFU 剥离能力）。', 'Trailer gate is open (mixed-client SFU stripping verified).');
    }
    if (gate === 'blocked_no_local_trailer') {
      return AppStrings.getOr('meeting.ftGateHint_2', '本次入会未启用本地包尾。如需标记收发抽样帧，请在开启追踪后重新入会。', 'Local packet trailer was disabled when joining this room. Enable tracing and rejoin to tag TX/RX frames.');
    }
    if (gate === 'blocked_no_track_frame_id') {
      return AppStrings.getOr('meeting.ftGateHint_3', '当前无未静音且启用 frame_id 的本地视频轨。', 'No unmuted local video track publishes frame_id metadata yet.');
    }
    if (gate === 'blocked_no_capable_peer') {
      return AppStrings.getOr('meeting.ftGateHint_4', '正在等待对端通告支持 cohavora.telemetry.ft.v1。', 'Waiting for a peer advertising cohavora.telemetry.ft.v1 support.');
    }
    if (gate === 'blocked_mixed_client') {
      return AppStrings.getOr('meeting.ftGateHint_5', '混部房间暂未验证 SFU 剥离能力，已安全阻断。', 'Mixed-client room blocked until SFU trailer stripping is verified.');
    }
    return AppStrings.getOr('meeting.ftGateHint_6', '追踪已关闭；包尾发送与抽样队列处于空闲状态。', 'Tracing is off; packet trailers and sampler queues are idle.');
  }

  public static ftTrailerStripped(): string {
    return AppStrings.getOr('meeting.ftTrailerStripped', '警告：检测到 SFU 或转发链路疑似剥离了该轨道的包尾。', 'Warning: SFU or forwarding path appears to strip packet trailers on this track.');
  }

  public static ftClockLabel(): string {
    return AppStrings.getOr('meeting.ftClockLabel', '跨端校时', 'Clock sync');
  }

  public static ftClockWaiting(): string {
    return AppStrings.getOr('meeting.ftClockWaiting', '等待对端', 'Waiting');
  }

  public static ftClockText(state: string): string {
    if (state === 'valid') {
      return AppStrings.getOr('meeting.ftClockText', '有效', 'Valid');
    }
    if (state === 'warming_up') {
      return AppStrings.getOr('meeting.ftClockText_1', '预热中', 'Warming up');
    }
    if (state === 'uncertain') {
      return AppStrings.getOr('meeting.ftClockText_2', '约', 'Uncertain');
    }
    if (state === 'stale') {
      return AppStrings.getOr('meeting.ftClockText_3', '已过期', 'Stale');
    }
    return AppStrings.getOr('meeting.ftClockText_4', '无效', 'Invalid');
  }

  public static ftClockNotValidHint(stateText: string, samples: number): string {
    return AppStrings.formatOr('meeting.ftClockNotValidHint_tpl0', '当前跨端校时为「{0}」（样本 {1} 个）；达到「有效」前单向网络耗时与端到端总耗时保持不可用。', 'Clock sync is {0} ({1} samples); one-way network and E2E totals stay unavailable until Valid.', stateText, samples);
  }

  public static ftE2eSubmit(): string {
    return AppStrings.getOr('meeting.ftE2eSubmit', 'T01→T19 提交', 'T01→T19 Submit');
  }

  public static ftE2eDisplay(): string {
    return AppStrings.getOr('meeting.ftE2eDisplay', 'T01→T20 上屏', 'T01→T20 Display');
  }

  public static ftPresentDelta(): string {
    return AppStrings.getOr('meeting.ftPresentDelta', 'T19→T20 呈现', 'T19→T20 Present');
  }

  public static ftStagesTitle(): string {
    return AppStrings.getOr('meeting.ftStagesTitle', '分阶段百分位耗时 (P50 / P95 / P99)', 'Per-stage percentiles (P50 / P95 / P99)');
  }

  public static ftNoSumNote(): string {
    return AppStrings.getOr('meeting.ftNoSumNote', '各阶段分位数值独立统计，请勿相加，亦勿与滚动窗口平均值混算。', 'Independent per-stage percentiles; do not sum stage medians or combine with rolling-window averages.');
  }

  public static qosUnavailable(): string {
    return AppStrings.getOr('meeting.qosUnavailable', '不可用', 'Unavailable');
  }

  public static ftKindText(kind: string, hasSamples: boolean): string {
    if (!hasSamples) {
      return AppStrings.getOr('meeting.ftKindText', '不可用', 'Unavailable');
    }
    if (kind === 'measured') {
      return AppStrings.getOr('meeting.ftKindText_1', '实测', 'Measured');
    }
    if (kind === 'estimated_native_presentation') {
      return AppStrings.getOr('meeting.ftKindText_2', '原生上屏估算', 'Native presentation est.');
    }
    if (kind === 'estimated') {
      return AppStrings.getOr('meeting.ftKindText_3', '跨端校时估算', 'Estimated (clock-synced)');
    }
    return AppStrings.getOr('meeting.ftKindText_4', '不可用', 'Unavailable');
  }

  public static ftStageLabel(stageKey: string): string {
    if (stageKey === 'rtcPreprocessUs') {
      return AppStrings.getOr('meeting.ftStageLabel', 'RTC 前处理 (T01→T03)', 'RTC preprocess (T01→T03)');
    }
    if (stageKey === 'encoderWaitUs') {
      return AppStrings.getOr('meeting.ftStageLabel_1', '编码等待 (T03→T04)', 'Encoder wait (T03→T04)');
    }
    if (stageKey === 'encodeUs') {
      return AppStrings.getOr('meeting.ftStageLabel_2', '编码 (T04→T05)', 'Encode (T04→T05)');
    }
    if (stageKey === 'encodeToTrailerUs') {
      return AppStrings.getOr('meeting.ftStageLabel_3', '编码输出→包尾 (T05→T06)', 'Encode → trailer (T05→T06)');
    }
    if (stageKey === 'trailerToFirstRtpUs') {
      return AppStrings.getOr('meeting.ftStageLabel_4', '包尾→RTP首发 (T06→T07)', 'Trailer → first RTP (T06→T07)');
    }
    if (stageKey === 'networkOneWayUs') {
      return AppStrings.getOr('meeting.ftStageLabel_5', '单向网络传输 (T07→T09)', 'Network one-way (T07→T09)');
    }
    if (stageKey === 'rxSpanUs') {
      return AppStrings.getOr('meeting.ftStageLabel_6', '收包跨度 (T09→T10)', 'RX packet span (T09→T10)');
    }
    if (stageKey === 'lastRtpToTrailerUs') {
      return AppStrings.getOr('meeting.ftStageLabel_7', '末包→解包尾 (T10→T11)', 'Last RTP → trailer (T10→T11)');
    }
    if (stageKey === 'trailerToDecodeUs') {
      return AppStrings.getOr('meeting.ftStageLabel_8', '解包尾→解码开始 (T11→T13)', 'Trailer → decode (T11→T13)');
    }
    if (stageKey === 'decodeUs') {
      return AppStrings.getOr('meeting.ftStageLabel_9', '解码 (T13→T14)', 'Decode (T13→T14)');
    }
    if (stageKey === 'decodeDeliveryUs') {
      return AppStrings.getOr('meeting.ftStageLabel_10', '解码交付 (T14→T15)', 'Decode delivery (T14→T15)');
    }
    if (stageKey === 'renderQueueUs') {
      return AppStrings.getOr('meeting.ftStageLabel_11', '渲染队列 (T15→T17)', 'Render queue (T15→T17)');
    }
    if (stageKey === 'rxTrailerToSubmitUs') {
      return AppStrings.getOr('meeting.ftStageLabel_12', '收端解包尾→提交 (T11→T19)', 'RX trailer → submit (T11→T19)');
    }
    if (stageKey === 'submitToDisplayUs') {
      return AppStrings.getOr('meeting.ftStageLabel_13', '提交→系统上屏 (T19→T20)', 'Submit → display (T19→T20)');
    }
    if (stageKey === 'e2eCaptureToSubmitUs') {
      return AppStrings.getOr('meeting.ftStageLabel_14', '端到端 采集→提交 (T01→T19)', 'E2E capture → submit (T01→T19)');
    }
    if (stageKey === 'e2eCaptureToDisplayUs') {
      return AppStrings.getOr('meeting.ftStageLabel_15', '端到端 采集→上屏 (T01→T20)', 'E2E capture → display (T01→T20)');
    }
    return stageKey;
  }

  public static ftCountersTitle(): string {
    return AppStrings.getOr('meeting.ftCountersTitle', '计数统计与最新样本帧', 'Counters & latest frame');
  }

  public static ftTxSent(): string {
    return AppStrings.getOr('meeting.ftTxSent', '发端已发', 'TX sent');
  }

  public static ftRxMatched(): string {
    return AppStrings.getOr('meeting.ftRxMatched', '收端配对 / 包尾', 'RX matched / trailers');
  }

  public static ftMissing(): string {
    return AppStrings.getOr('meeting.ftMissing', '缺失 (缺包尾/缺TX/超时)', 'Missing (trailer/TX/expired)');
  }

  public static ftDropped(): string {
    return AppStrings.getOr('meeting.ftDropped', '丢弃 (覆盖/容量/预算/池满)', 'Drops (ovw/cap/budget/pool)');
  }

  public static ftPresCounts(): string {
    return AppStrings.getOr('meeting.ftPresCounts', '上屏反馈状态计数', 'Presentation counts');
  }

  public static ftLatestFrame(): string {
    return AppStrings.getOr('meeting.ftLatestFrame', '最新样本帧', 'Latest frame');
  }

  public static ftPresStatusText(status: string): string {
    if (status === 'confirmed') {
      return AppStrings.getOr('meeting.ftPresStatusText', '已确认', 'Confirmed');
    }
    if (status === 'pending') {
      return AppStrings.getOr('meeting.ftPresStatusText_1', '待确认', 'Pending');
    }
    if (status === 'superseded') {
      return AppStrings.getOr('meeting.ftPresStatusText_2', '已覆盖', 'Superseded');
    }
    if (status === 'disjoint') {
      return AppStrings.getOr('meeting.ftPresStatusText_3', '时间轴重置', 'Disjoint');
    }
    if (status === 'occluded') {
      return AppStrings.getOr('meeting.ftPresStatusText_4', '被遮挡', 'Occluded');
    }
    if (status === 'timeout') {
      return AppStrings.getOr('meeting.ftPresStatusText_5', '超时', 'Timeout');
    }
    if (status === 'reset') {
      return AppStrings.getOr('meeting.ftPresStatusText_6', '重置清除', 'Reset');
    }
    return AppStrings.getOr('meeting.ftPresStatusText_7', '不支持', 'Unsupported');
  }

  public static ftUnavailableNote(): string {
    return AppStrings.getOr('meeting.ftUnavailableNote', '以下环节无可用实测途径，保持空缺（绝不捏造）：摄像头传感器曝光、Pacer/网卡出线、SFU 上下行拆分、Jitter Buffer 独占耗时、GPU 实际执行、显示器发光。', 'Unavailable without estimation (never fabricated): camera sensor exposure, pacer/NIC egress, SFU up/down split, exclusive jitter buffer, GPU execution, display photons.');
  }

  public static ftNoTracks(): string {
    return AppStrings.getOr('meeting.ftNoTracks', '暂无远端视频轨道同帧样本。', 'Waiting for remote video track samples.');
  }

  public static ftTrackedSuffix(): string {
    return AppStrings.getOr('meeting.ftTrackedSuffix', ' (已订阅追踪)', ' (tracked)');
  }

  public static qosExportDiagnosticsBtn(): string {
    return AppStrings.getOr('meeting.qosExportDiagnosticsBtn', '导出脱敏诊断包 (.json)', 'Export Redacted Diagnostics (.json)');
  }

  public static qosDiagnosticsSavedToast(): string {
    return AppStrings.getOr('meeting.qosDiagnosticsSavedToast', '诊断包已成功导出', 'Diagnostics JSON exported');
  }

  public static qosTrendHeader(): string {
    return AppStrings.getOr('meeting.qosTrendHeader', '近 60 秒上下行码率趋势（kbps）', '60-second bitrate trend (kbps)');
  }

  public static qosRttTrendHeader(): string {
    return AppStrings.getOr('meeting.qosRttTrendHeader', '近 60 秒 RTT 往返延迟趋势（ms）', '60-second round-trip time trend (ms)');
  }

  public static qosWaitingForSamples(): string {
    return AppStrings.getOr('meeting.qosWaitingForSamples', '采样积累中（至少需要 2 个点）', 'Waiting for at least two samples');
  }

  public static qosTrendPeak(value: number, unit: string): string {
    return AppStrings.formatOr('meeting.qosTrendPeak_tpl0', '峰值 {0} {1}', 'Peak: {0} {1}', value, unit);
  }

  public static qosSamplingHint(): string {
    return AppStrings.getOr('meeting.qosSamplingHint', '实时采样 · 保留最近 60 秒趋势', 'Live samples · up to 60 seconds of history');
  }

  public static qosSamples(count: number): string {
    return AppStrings.formatOr('meeting.qosSamples_tpl0', '{0} 个采样点', '{0} samples', count);
  }

  public static qosQualityLabel(tier: number): string {
    if (tier < 0) {
      return AppStrings.getOr('meeting.qosQualityLabel', '未知', 'Unknown');
    }
    const labels: Array<string> = MeetingStrings.isEn() ? ['Excellent', 'Good', 'Fair', 'Poor', 'Critical'] :
      ['极佳', '良好', '一般', '较差', '很差'];
    return labels[tier] ?? (AppStrings.getOr('meeting.qosQualityLabel_1', '未知', 'Unknown'));
  }

  public static qosBitrateLegend(up: number, down: number): string {
    return AppStrings.formatOr('meeting.qosBitrateLegend_tpl0', '绿线：上行 {0} kbps · 蓝线：下行 {1} kbps', 'Green: up {0} kbps · Blue: down {1} kbps', up, down);
  }

  public static pipelineTrackLabel(local: boolean, sid: string): string {
    const title: string = MeetingStrings.isEn() ? (local ? 'Local video' : 'Remote video') :
      (local ? '本端视频' : '远端视频');
    return `${title} · ${sid}`;
  }

  public static pipelineTrackLabelByIndex(local: boolean, trackIndex: number, fallbackRef: string): string {
    const title: string = MeetingStrings.isEn() ? (local ? 'Local video' : 'Remote video') :
      (local ? '本端视频' : '远端视频');
    if (trackIndex > 0) {
      return `${title} #${trackIndex}`;
    }
    return fallbackRef.length > 0 ? `${title} · ${fallbackRef}` : title;
  }

  public static pipelineReasonLabel(reason: string): string {
    const en: boolean = MeetingStrings.isEn();
    if (reason === 'warming_up') return AppStrings.getOr('meeting.pipelineReasonLabel', '预热采样中', 'Warming up');
    if (reason === 'no_samples') return AppStrings.getOr('meeting.pipelineReasonLabel_1', '暂无样本', 'No samples');
    if (reason === 'counter_reset') return AppStrings.getOr('meeting.pipelineReasonLabel_2', '计数器已重置', 'Counters reset');
    if (reason === 'expired') return AppStrings.getOr('meeting.pipelineReasonLabel_3', '已过期', 'Expired');
    if (reason === 'unsupported') return AppStrings.getOr('meeting.pipelineReasonLabel_4', '当前不支持', 'Unsupported');
    if (reason === 'quantized_zero') return AppStrings.getOr('meeting.pipelineReasonLabel_5', '< 1 ms（粗粒度归零）', '< 1 ms (coarse)');
    return '—';
  }

  public static qosMetricLabel(label: string): string {
    return MeetingStrings.isEn() ? label : (QOS_METRIC_LABELS_ZH[label] ?? label);
  }

  public static qosHardwareBadge(isHw: boolean): string {
    if (MeetingStrings.isEn()) {
      return isHw ? 'Hardware' : 'Software';
    }
    return isHw ? '硬件加速' : '软件编解码';
  }

  public static tabCaptionsMinutes(): string {
    return AppStrings.getOr('meeting.tabCaptionsMinutes', '字幕与纪要', 'Captions & Minutes');
  }

  public static tabAiCopilot(): string {
    return AppStrings.getOr('meeting.tabAiCopilot', 'AI 助手', 'AI Copilot');
  }

  public static roomAgentBtn(mode: string): string {
    if (mode === 'room_agent') {
      return AppStrings.getOr('meeting.roomAgentBtn', '共享字幕代理：已开', 'Room Agent: ON');
    }
    if (mode === 'conflict') {
      return AppStrings.getOr('meeting.roomAgentBtn_1', '接管字幕代理', 'Take Over Agent');
    }
    if (mode === 'starting') {
      return AppStrings.getOr('meeting.roomAgentBtn_2', '启动代理中...', 'Starting Agent...');
    }
    return AppStrings.getOr('meeting.roomAgentBtn_3', '共享字幕代理', 'Room Agent');
  }

  public static translationToggle(enabled: boolean, targetLang: string): string {
    if (MeetingStrings.isEn()) {
      return enabled ? `Translate -> ${targetLang || 'zh-CN'}` : 'Translate: OFF';
    }
    return enabled ? `翻译 -> ${targetLang || 'zh-CN'}` : '双语翻译：关';
  }

  public static minutesSummaryLabel(): string {
    return AppStrings.getOr('meeting.minutesSummaryLabel', '会议摘要', 'Summary');
  }

  public static minutesKeyPointsLabel(): string {
    return AppStrings.getOr('meeting.minutesKeyPointsLabel', '核心要点', 'Key Points');
  }

  public static minutesDecisionsLabel(): string {
    return AppStrings.getOr('meeting.minutesDecisionsLabel', '关键结论', 'Decisions');
  }

  public static minutesActionsLabel(): string {
    return AppStrings.getOr('meeting.minutesActionsLabel', '待办事项', 'Action Items');
  }

  public static exportMinutesMdBtn(): string {
    return AppStrings.getOr('meeting.exportMinutesMdBtn', '导出纪要 (.md)', 'Export Markdown (.md)');
  }

  public static minutesExportedToast(): string {
    return AppStrings.getOr('meeting.minutesExportedToast', '会议纪要已导出', 'Minutes Markdown saved');
  }

  public static copilotEmptyHint(): string {
    return AppStrings.getOr('meeting.copilotEmptyHint', '向 AI 助手提问以总结会议要点、查询参会者/日程/联系人，或发起需确认的会控操作。', 'Ask Copilot to summarize discussions, inspect participants, adjust settings, or prepare meeting actions.');
  }

  public static copilotInputPlaceholder(): string {
    return AppStrings.getOr('meeting.copilotInputPlaceholder', '向 AI 助手提问或下达指令...', 'Ask AI Copilot anything...');
  }

  public static copilotSendBtn(): string {
    return AppStrings.getOr('meeting.copilotSendBtn', '发送', 'Send');
  }

  public static copilotCancelBtn(): string {
    return AppStrings.getOr('meeting.copilotCancelBtn', '中断', 'Stop');
  }

  public static copilotClearBtn(): string {
    return AppStrings.getOr('meeting.copilotClearBtn', '清空', 'Clear');
  }

  public static copilotUserLabel(): string {
    return AppStrings.getOr('meeting.copilotUserLabel', '我', 'You');
  }

  public static copilotAssistantLabel(): string {
    return AppStrings.getOr('meeting.copilotAssistantLabel', 'AI 助手', 'Copilot');
  }

  public static copilotErrorLabel(): string {
    return AppStrings.getOr('meeting.copilotErrorLabel', '提示', 'Error');
  }

  public static copilotConfirmBtn(): string {
    return AppStrings.getOr('meeting.copilotConfirmBtn', '确认执行', 'Confirm & Execute');
  }

  public static copilotRejectBtn(): string {
    return AppStrings.getOr('meeting.copilotRejectBtn', '取消操作', 'Reject');
  }

  public static copilotActionStatusLabel(status: string): string {
    if (status === 'executed') {
      return AppStrings.getOr('meeting.copilotActionStatusLabel', '已执行', 'Executed');
    }
    if (status === 'rejected') {
      return AppStrings.getOr('meeting.copilotActionStatusLabel_1', '已拒绝', 'Rejected');
    }
    if (status === 'failed') {
      return AppStrings.getOr('meeting.copilotActionStatusLabel_2', '执行失败', 'Failed');
    }
    return AppStrings.getOr('meeting.copilotActionStatusLabel_3', '待确认', 'Pending Confirmation');
  }

  public static captionDisplayLabel(): string {
    return AppStrings.getOr('meeting.captionDisplayLabel', '显示', 'Mode');
  }

  public static captionModeBilingual(): string {
    return AppStrings.getOr('meeting.captionModeBilingual', '双语', 'Bilingual');
  }

  public static captionModeTranslatedOnly(): string {
    return AppStrings.getOr('meeting.captionModeTranslatedOnly', '仅译文', 'Translated');
  }

  public static captionModeOriginalOnly(): string {
    return AppStrings.getOr('meeting.captionModeOriginalOnly', '仅原文', 'Original');
  }

  public static shareContentHiddenBanner(): string {
    return AppStrings.get('share_content_hidden_banner');
  }

  public static shareContentHiddenPill(): string {
    return AppStrings.getOr('meeting.shareContentHiddenPill', '画面已隐藏', 'Hidden');
  }

  public static shareSwitchSourceUnsupportedToast(): string {
    return AppStrings.getOr('meeting.shareSwitchSourceUnsupportedToast', '当前共享源暂不支持切换', 'Source switching is not active right now');
  }

  public static aiNotConfiguredGuide(): string {
    return AppStrings.get('assistant_not_configured');
  }

  public static openAiSettingsBtn(): string {
    return AppStrings.getOr('meeting.openAiSettingsBtn', 'AI 设置', 'AI Settings');
  }

  public static copilotPanelTitle(): string {
    return AppStrings.getOr('meeting.copilotPanelTitle', '会中 AI 助手', 'In-Meeting AI Copilot');
  }

  public static copilotExportedToast(): string {
    return AppStrings.getOr('meeting.copilotExportedToast', 'AI 对话已复制为 Markdown', 'Copilot conversation copied as Markdown');
  }

  public static dtmfTileTitle(): string {
    return AppStrings.getOr('meeting.dtmfTileTitle', 'SIP 拨号盘 (DTMF)', 'SIP Dialpad (DTMF)');
  }

  public static dtmfSheetTitle(): string {
    return AppStrings.getOr('meeting.dtmfSheetTitle', 'SIP DTMF 拨号盘', 'SIP DTMF Keypad');
  }

  public static dtmfE2eeBlocked(): string {
    return AppStrings.getOr('meeting.dtmfE2eeBlocked', '端到端加密会议中不支持发送 DTMF 拨号信号。', 'DTMF signaling is disabled in end-to-end encrypted meetings.');
  }

  public static dtmfNoSipParticipant(): string {
    return AppStrings.getOr('meeting.dtmfNoSipParticipant', '当前会议暂无远端 SIP 电话参会端，拨号按键已禁用。', 'No remote SIP phone participant in this meeting. Keypad is disabled.');
  }

  public static dtmfBoundTargetLabel(name: string): string {
    return AppStrings.formatOr('meeting.dtmfBoundTargetLabel_tpl0', '目标 SIP 参会端：{0}', 'Target SIP endpoint: {0}', name);
  }

  public static dtmfSelectTargetLabel(): string {
    return AppStrings.getOr('meeting.dtmfSelectTargetLabel', '选择目标 SIP 参会端', 'Select Target SIP Endpoint');
  }

  public static dtmfSentToast(): string {
    return AppStrings.getOr('meeting.dtmfSentToast', '已发送 DTMF 按键音', 'DTMF tone sent');
  }

  public static dtmfFailedToast(): string {
    return AppStrings.getOr('meeting.dtmfFailedToast', '发送 DTMF 按键失败', 'Failed to send DTMF tone');
  }

  public static dtmfExtendedToggle(shown: boolean): string {
    if (MeetingStrings.isEn()) {
      return shown ? 'Hide A–D Keys' : 'Show A–D Keys';
    }
    return shown ? '收起 A–D 键' : '展开 A–D 键';
  }

  public static dtmfClearBtn(): string {
    return AppStrings.getOr('meeting.dtmfClearBtn', '清空', 'Clear');
  }

  public static dtmfEmptyHistory(): string {
    return AppStrings.getOr('meeting.dtmfEmptyHistory', '点击数字按键发送 RFC 4733 DTMF 音频信号', 'Tap keypad digits to send RFC 4733 DTMF');
  }

  public static dtmfCloseBtn(): string {
    return AppStrings.getOr('meeting.dtmfCloseBtn', '完成', 'Done');
  }

  public static moreDanmakuTile(): string {
    return AppStrings.getOr('meeting.moreDanmakuTile', '弹幕互动', 'Danmaku');
  }

  public static moreDanmakuToggleTile(visible: boolean): string {
    if (MeetingStrings.isEn()) {
      return visible ? 'Hide Danmaku' : 'Show Danmaku';
    }
    return visible ? '隐藏弹幕' : '显示弹幕';
  }

  public static morePollsTile(): string {
    return AppStrings.getOr('meeting.morePollsTile', '会议投票', 'Polls');
  }

  public static moreVideoEffectsTile(): string {
    return AppStrings.getOr('meeting.moreVideoEffectsTile', '视频特效', 'Effects');
  }

  public static danmakuSendFailedToast(reasonCode: string): string {
    if (MeetingStrings.isEn()) {
      if (reasonCode === 'rate_limited') {
        return 'Sending too fast — please wait for cooldown';
      }
      if (reasonCode === 'policy_disabled') {
        return 'Danmaku is currently disabled by host';
      }
      if (reasonCode === 'host_only') {
        return 'Only host or co-host can send danmaku now';
      }
      return 'Failed to send danmaku';
    }
    if (reasonCode === 'rate_limited') {
      return '弹幕发送过快，请等待冷却后重试';
    }
    if (reasonCode === 'policy_disabled') {
      return '主持人已关闭全房弹幕';
    }
    if (reasonCode === 'host_only') {
      return '当前仅主持人或联席主持人可发送弹幕';
    }
    return '发送弹幕失败';
  }

  public static pollActionFailedToast(detail: string): string {
    const clean: string = detail.trim();
    if (MeetingStrings.isEn()) {
      return clean.length > 0 ? `Poll action failed: ${clean}` : 'Poll action failed';
    }
    return clean.length > 0 ? `投票操作失败：${clean}` : '投票操作失败';
  }

  public static danmakuOverlayStrings(): DanmakuOverlayStrings {
    return {
      composerTitle: AppStrings.getOr('a11y_meeting_danmaku', '弹幕互动', 'Live Danmaku'),
      inputPlaceholder: AppStrings.getOr('meeting.danmaku.inputPlaceholder', '发送实时弹幕（最多 80 字）...', 'Send a live danmaku (up to 80 chars)…'),
      sendLabel: MeetingStrings.send(),
      cooldownFormat: AppStrings.getOr('meeting.danmaku.cooldownFormat', '冷却 {sec}s', 'Wait {sec}s'),
      sizeNormalLabel: AppStrings.getOr('meeting.danmaku.sizeNormalLabel', '标准 20vp', 'Normal 20vp'),
      sizeLargeLabel: AppStrings.getOr('meeting.danmaku.sizeLargeLabel', '大字 24vp', 'Large 24vp'),
      styleScrollLabel: AppStrings.getOr('meeting.danmaku.styleScrollLabel', '滚动', 'Scroll'),
      styleTopPinnedLabel: AppStrings.getOr('meeting.danmaku.styleTopPinnedLabel', '置顶', 'Top Pin'),
      visibleOnLabel: AppStrings.getOr('meeting.danmaku.visibleOnLabel', '弹幕：开', 'Danmaku: On'),
      visibleOffLabel: AppStrings.getOr('meeting.danmaku.visibleOffLabel', '弹幕：隐', 'Danmaku: Off'),
      policyEnabledLabel: AppStrings.getOr('meeting.danmaku.policyEnabledLabel', '全员弹幕', 'Room Open'),
      policyHostOnlyLabel: AppStrings.getOr('meeting.danmaku.policyHostOnlyLabel', '仅主持人', 'Host Only'),
      disabledBannerLabel: AppStrings.getOr('meeting.danmaku.disabledBannerLabel', '主持人已关闭全房弹幕', 'Danmaku has been disabled by the host'),
      hostOnlyBannerLabel: AppStrings.getOr('meeting.danmaku.hostOnlyBannerLabel', '当前仅主持人/联席主持人可发弹幕', 'Only host / co-host can send danmaku'),
      closeLabel: AppStrings.getOr('share.collapse', '收起', 'Hide')
    };
  }

  public static pollUiStrings(): PollUiStrings {
    return {
      sheetTitle: AppStrings.getOr('a11y_meeting_polls', '会议投票', 'Meeting Polls'),
      newPollBtn: AppStrings.getOr('meeting.poll.newPollBtn', '+ 发起投票', '+ New Poll'),
      closeBtn: AppStrings.get('action_close'),
      emptyTitle: AppStrings.getOr('meeting.poll.emptyTitle', '暂无会议投票', 'No Polls Yet'),
      emptySubtitle: AppStrings.getOr('meeting.poll.emptySubtitle', '主持人或联席主持人发起投票后，参会人可在此实时参与', 'Polls launched by the host or co-host will appear here in real time'),
      statusOpen: AppStrings.getOr('meeting.poll.statusOpen', '进行中', 'Open'),
      statusClosed: AppStrings.getOr('meeting.poll.statusClosed', '已截止', 'Closed'),
      statusPublished: AppStrings.getOr('meeting.poll.statusPublished', '已公示', 'Published'),
      statusCancelled: AppStrings.getOr('meeting.poll.statusCancelled', '已作废', 'Cancelled'),
      statusArchived: AppStrings.getOr('meeting.poll.statusArchived', '已归档', 'Archived'),
      singleChoiceBadge: AppStrings.getOr('meeting.poll.singleChoiceBadge', '单选', 'Single'),
      multipleChoiceBadge: AppStrings.getOr('meeting.poll.multipleChoiceBadge', '多选', 'Multiple'),
      anonymousBadge: AppStrings.getOr('meeting.poll.anonymousBadge', '匿名', 'Anonymous'),
      namedBadge: AppStrings.getOr('meeting.poll.namedBadge', '实名', 'Named'),
      visibilityLivePublic: AppStrings.getOr('meeting.poll.visibilityLivePublic', '实时公开', 'Live Public'),
      visibilityAfterVote: AppStrings.getOr('meeting.poll.visibilityAfterVote', '投票后可见', 'After Vote'),
      visibilityHostUntilPublished: AppStrings.getOr('meeting.poll.visibilityHostUntilPublished', '公示前仅主持人可见', 'Host Until Published'),
      votesUnit: AppStrings.getOr('meeting.poll.votesUnit', '票', 'votes'),
      votersUnit: AppStrings.getOr('meeting.poll.votersUnit', '人参与', 'voters'),
      creatorLabel: AppStrings.getOr('meeting.poll.creatorLabel', '发起人：', 'Created by '),
      hiddenCountsHint: AppStrings.getOr('meeting.poll.hiddenCountsHint', '票数暂不公开，待满足条件后展示', 'Vote counts remain hidden until visibility conditions are met'),
      myVoteBadge: AppStrings.getOr('meeting.poll.myVoteBadge', '已选', 'Picked'),
      submitVoteBtn: AppStrings.getOr('meeting.poll.submitVoteBtn', '提交投票', 'Vote'),
      updateVoteBtn: AppStrings.getOr('meeting.poll.updateVoteBtn', '修改投票', 'Update Vote'),
      votedBadge: AppStrings.getOr('meeting.poll.votedBadge', '已投票', 'Voted'),
      actionCloseBtn: AppStrings.getOr('meeting.poll.actionCloseBtn', '结束投票', 'Close Poll'),
      actionPublishBtn: AppStrings.getOr('meeting.poll.actionPublishBtn', '公布结果', 'Publish'),
      actionUnpublishBtn: AppStrings.getOr('meeting.poll.actionUnpublishBtn', '停止公示', 'Unpublish'),
      actionCancelBtn: AppStrings.getOr('meeting.poll.actionCancelBtn', '作废', 'Cancel'),
      actionArchiveBtn: AppStrings.getOr('meeting.poll.actionArchiveBtn', '归档', 'Archive'),
      viewVotersBtn: AppStrings.getOr('meeting.poll.viewVotersBtn', '实名明细', 'Voters'),
      backToPollsBtn: AppStrings.getOr('meeting.poll.backToPollsBtn', '返回投票', 'Back to polls'),
      retryDetailBtn: AppStrings.get('action_retry'),
      loadMoreVotersBtn: AppStrings.getOr('meeting.poll.loadMoreVotersBtn', '加载更多投票人', 'Load more voters'),
      loadingVotersLabel: AppStrings.getOr('meeting.poll.loadingVotersLabel', '正在加载投票名单…', 'Loading voters…'),
      noVotersLabel: AppStrings.getOr('meeting.poll.noVotersLabel', '暂无投票明细', 'No voters recorded yet'),
      exportJsonBtn: AppStrings.getOr('meeting.poll.exportJsonBtn', '导出 JSON', 'Export JSON'),
      exportCsvBtn: AppStrings.getOr('meeting.poll.exportCsvBtn', '导出 CSV', 'Export CSV'),
      exportSuccessPrefix: AppStrings.getOr('meeting.poll.exportSuccessPrefix', '已导出至 ', 'Exported to '),
      exportEmptyError: AppStrings.getOr('meeting.poll.exportEmptyError', '当前投票暂无可导出内容', 'Nothing to export for this poll'),
      exportFailedError: AppStrings.getOr('meeting.poll.exportFailedError', '导出投票结果失败', 'Failed to export poll results'),
      createFormTitle: AppStrings.getOr('meeting.poll.createFormTitle', '发起新投票', 'Create Poll'),
      questionPlaceholder: AppStrings.getOr('meeting.poll.questionPlaceholder', '输入投票主题或问题…', 'Enter poll question…'),
      optionPlaceholderPrefix: AppStrings.getOr('meeting.poll.optionPlaceholderPrefix', '选项 ', 'Option '),
      addOptionBtn: AppStrings.getOr('meeting.poll.addOptionBtn', '+ 添加选项', '+ Add Option'),
      removeOptionBtn: AppStrings.getOr('meeting.removeOne', '删除', 'Remove'),
      choiceSingleLabel: AppStrings.getOr('meeting.poll.choiceSingleLabel', '单选模式', 'Single Choice'),
      choiceMultiLabel: AppStrings.getOr('meeting.poll.choiceMultiLabel', '多选模式', 'Multiple Choice'),
      anonymousToggleLabel: AppStrings.getOr('meeting.poll.anonymousToggleLabel', '匿名投票', 'Anonymous Voting'),
      minChoicesLabel: AppStrings.getOr('meeting.poll.minChoicesLabel', '最少选择项数', 'Minimum choices'),
      maxChoicesLabel: AppStrings.getOr('meeting.poll.maxChoicesLabel', '最多选择项数', 'Maximum choices'),
      allowChangeToggleLabel: AppStrings.getOr('meeting.poll.allowChangeToggleLabel', '允许修改投票', 'Allow Vote Change'),
      publishOnCloseToggleLabel: AppStrings.getOr('meeting.poll.publishOnCloseToggleLabel', '结束时自动公示结果', 'Auto-Publish on Close'),
      durationLabel: AppStrings.getOr('meeting.poll.durationLabel', '投票时长', 'Duration'),
      durationManualLabel: AppStrings.getOr('meeting.poll.durationManualLabel', '手动结束', 'Manual'),
      visibilitySectionLabel: AppStrings.getOr('meeting.poll.visibilitySectionLabel', '结果可见范围', 'Results Visibility'),
      launchPollBtn: AppStrings.getOr('meeting.poll.launchPollBtn', '发布投票', 'Launch Poll'),
      cancelCreateBtn: AppStrings.get('action_cancel'),
      deadlinePrefix: AppStrings.getOr('meeting.poll.deadlinePrefix', '截止时间 ', 'Ends at ')
    };
  }

  public static videoEffectsSheetStrings(): VideoEffectsSheetStrings {
    return {
      title: AppStrings.getOr('meeting.effects.title', '视频特效与动态插件', 'Video Effects & Plugins'),
      closeBtn: AppStrings.get('action_done'),
      resetAllBtn: AppStrings.getOr('meeting.effects.resetAllBtn', '全部重置', 'Reset All'),
      tabBackground: AppStrings.getOr('meeting.effects.tabBackground', '虚拟背景', 'Background'),
      tabBeauty: AppStrings.getOr('settings.camera_beauty_btn', '肤质美颜', 'Beauty'),
      tabReshape: AppStrings.getOr('meeting.effects.tabReshape', '五官微调', 'Reshape'),
      tabPlugins: AppStrings.getOr('meeting.effects.tabPlugins', '插件列表', 'Plugins'),
      vbgSectionTitle: AppStrings.get('effects_vbg_section_title'),
      vbgPresetOff: AppStrings.get('effects_vbg_preset_off'),
      vbgPresetBlur: AppStrings.get('effects_vbg_preset_blur'),
      vbgPresetStudioBlue: AppStrings.get('effects_vbg_preset_studio_blue'),
      vbgPresetWarmOffice: AppStrings.get('effects_vbg_preset_warm_office'),
      vbgPresetMintGlass: AppStrings.get('effects_vbg_preset_mint_glass'),
      addCustomImageBtn: AppStrings.getOr('meeting.effects.addCustomImageBtn', '+ 自定义图', '+ Photo'),
      removeCustomBtn: MeetingStrings.removeOne(),
      blurStrengthLabel: AppStrings.getOr('meeting.effects.blurStrengthLabel', '背景虚化强度', 'Background Blur'),
      edgeFeatherLabel: AppStrings.getOr('meeting.effects.edgeFeatherLabel', '边缘引导羽化', 'Edge Feather'),
      beautyEnableLabel: AppStrings.getOr('meeting.effects.beautyEnableLabel', '启用肤质美颜', 'Skin Beauty'),
      beautyResetBtn: AppStrings.getOr('meeting.effects.beautyResetBtn', '重置美颜', 'Reset Beauty'),
      beautySmooth: AppStrings.getOr('meeting.effects.beautySmooth', '精细磨皮', 'Skin Smooth'),
      beautyWhiten: AppStrings.getOr('meeting.effects.beautyWhiten', '自然美白', 'Brighten / Whiten'),
      beautyRosiness: AppStrings.getOr('meeting.effects.beautyRosiness', '气色红润', 'Rosiness'),
      beautySharpen: AppStrings.getOr('meeting.effects.beautySharpen', '清晰锐化', 'Clarity Sharpen'),
      beautyLutStrength: AppStrings.getOr('meeting.effects.beautyLutStrength', '滤镜调色 (LUT)', 'Color Filter (LUT)'),
      reshapeEnableLabel: AppStrings.getOr('meeting.effects.reshapeEnableLabel', '启用五官微调（8 维）', 'Facial Reshape (8-Dim)'),
      reshapeResetBtn: AppStrings.getOr('meeting.effects.reshapeResetBtn', '重置微调', 'Reset Reshape'),
      reshapeSingleFaceHint: AppStrings.getOr('meeting.effects.reshapeSingleFaceHint', '主讲人单脸锁定防路人误形变（max_faces = 1）', 'Primary speaker single-face lock (max_faces = 1)'),
      reshapeSlimFace: AppStrings.getOr('meeting.effects.reshapeSlimFace', '瘦脸', 'Face Slim'),
      reshapeJawSlim: AppStrings.getOr('meeting.effects.reshapeJawSlim', 'V 脸窄颌', 'V-Face Jaw'),
      reshapeChinLength: AppStrings.getOr('meeting.effects.reshapeChinLength', '下巴调节', 'Chin Length'),
      reshapeEyeEnlarge: AppStrings.getOr('meeting.effects.reshapeEyeEnlarge', '自然大眼', 'Eye Enlarge'),
      reshapeNoseSlim: AppStrings.getOr('meeting.effects.reshapeNoseSlim', '鼻翼收窄', 'Nose Slim'),
      reshapeMouthWidth: AppStrings.getOr('meeting.effects.reshapeMouthWidth', '唇形微调', 'Mouth Shape'),
      reshapeForehead: AppStrings.getOr('meeting.effects.reshapeForehead', '额头高度', 'Forehead'),
      reshapeBrowLift: AppStrings.getOr('meeting.effects.reshapeBrowLift', '眉眼提升', 'Brow Lift'),
      pluginsEmptyHint: AppStrings.getOr('settings.fx_plugins_empty_hint',
        '暂无外部视频插件，当前运行内置开源零拷贝特效管线。', 'No external video plugins loaded. Built-in pipeline active.'),
      e2eeActiveBanner: AppStrings.getOr('meeting.effects.e2eeActiveBanner', '当前为强制 E2EE 会议，未签名外部插件已自动阻断。', 'E2EE Required: unsigned external plugins are blocked automatically.'),
      e2eeBlockedBannerPrefix: AppStrings.getOr('settings.fx_e2ee_blocked_prefix',
        '强制 E2EE 会议已拦截未签名插件：', 'Blocked in E2EE room: '),
      badgeBuiltin: AppStrings.getOr('settings.fx_badge_builtin', '内置', 'Built-in'),
      badgeSigned: AppStrings.getOr('settings.fx_badge_signed', 'Ed25519 已签名', 'Ed25519 Signed'),
      badgeUnsigned: AppStrings.getOr('settings.fx_badge_unsigned', '未签名', 'Unsigned'),
      badgeE2eeBlocked: AppStrings.getOr('settings.fx_badge_e2ee_blocked', 'E2EE 已阻断', 'E2EE Blocked'),
      badgeActive: AppStrings.getOr('settings.fx_badge_active', '已启用', 'Active'),
      activateBtn: AppStrings.getOr('settings.fx_activate_btn', '启用', 'Enable'),
      deactivateBtn: AppStrings.getOr('settings.fx_deactivate_btn', '停用', 'Disable'),
      inspectSchemaBtn: AppStrings.getOr('meeting.effects.inspectSchemaBtn', '参数', 'Params'),
      schemaSectionTitle: AppStrings.getOr('meeting.effects.schemaSectionTitle', '动态 Schema 参数面板', 'Dynamic Schema Controls'),
      schemaEmptyHint: AppStrings.getOr('meeting.effects.schemaEmptyHint', '点击插件右侧“参数”查看或调整声明式属性。', 'Select a plugin or tap Params to inspect schema properties.'),
      pickImageFailed: AppStrings.getOr('meeting.effects.pickImageFailed', '导入自定义背景图失败', 'Unable to import selected background image'),
      compareOriginalLabel: AppStrings.get('effects_compare_original'),
      compareOriginalActiveLabel: AppStrings.get('effects_compare_active_meeting'),
      compareOriginalActivePlainLabel: AppStrings.get('effects_compare_active_plain'),
      aiStatusRealModelLabel: AppStrings.get('effects_ai_status_ready'),
      aiStatusDownloadingLabel: AppStrings.get('effects_ai_status_downloading'),
      aiStatusFallbackLabel: AppStrings.get('effects_ai_status_fallback'),
      previewCameraOffHint: AppStrings.get('effects_preview_cam_off'),
      previewEnableCameraBtn: AppStrings.get('effects_preview_enable_cam'),
      previewPermissionDeniedHint: AppStrings.get('effects_preview_perm_denied'),
      previewGrantCameraBtn: AppStrings.get('effects_preview_grant_cam'),
      switchCameraLabel: AppStrings.get('effects_switch_camera')
    };
  }
}
