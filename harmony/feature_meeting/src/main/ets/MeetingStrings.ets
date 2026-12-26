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
    return AppStrings.currentLanguageCode() === 'en';
  }

  public static noMeetingTitle(): string {
    return MeetingStrings.isEn() ? 'No Active Meeting' : '当前暂无进行中会议';
  }

  public static leave(): string {
    return MeetingStrings.isEn() ? 'Leave' : '离开';
  }

  public static mic(): string {
    return MeetingStrings.isEn() ? 'Mic' : '麦克风';
  }

  public static unmuted(): string {
    return MeetingStrings.isEn() ? 'Mic On' : '解除静音';
  }

  public static muted(): string {
    return MeetingStrings.isEn() ? 'Muted' : '静音';
  }

  public static speaker(): string {
    return MeetingStrings.isEn() ? 'Audio' : '扬声器';
  }

  public static camera(): string {
    return MeetingStrings.isEn() ? 'Video' : '摄像头';
  }

  public static share(): string {
    return MeetingStrings.isEn() ? 'Share' : '共享屏幕';
  }

  public static sharing(): string {
    return MeetingStrings.isEn() ? 'Sharing' : '共享中';
  }

  public static whiteboard(): string {
    return MeetingStrings.isEn() ? 'Board' : '白板';
  }

  public static chat(): string {
    return MeetingStrings.isEn() ? 'Chat' : '聊天';
  }

  public static more(): string {
    return MeetingStrings.isEn() ? 'More' : '更多';
  }

  public static participantsCount(count: number): string {
    return MeetingStrings.isEn() ? `${count} in room` : `${count} 人参会`;
  }

  public static reconnecting(attempt: number): string {
    return MeetingStrings.isEn() ? `Reconnecting (${attempt})...` : `网络重连中 (${attempt})...`;
  }

  public static meetingConnecting(): string {
    return MeetingStrings.isEn() ? 'Connecting' : '正在连接';
  }

  public static audioOutputChanged(label: string): string {
    return MeetingStrings.isEn() ? `Audio output: ${label}` : `音频输出：${label}`;
  }

  public static e2eeActive(): string {
    return MeetingStrings.isEn() ? 'E2EE On' : '端到端加密';
  }

  public static localSharingStageTitle(): string {
    return MeetingStrings.isEn() ? 'You are sharing your screen' : '你正在共享本地屏幕';
  }

  public static localSharePaused(): string {
    return MeetingStrings.isEn() ? 'Screen share is paused' : '屏幕共享已暂停';
  }

  public static remoteShareTitle(name: string): string {
    const label: string = name.trim().length > 0 ? name : (MeetingStrings.isEn() ? 'Participant' : '参会成员');
    return MeetingStrings.isEn() ? `${label} is sharing` : `${label} 正在共享屏幕`;
  }

  public static annotateBtn(): string {
    return MeetingStrings.isEn() ? 'Annotate' : '批注';
  }

  public static shareConsoleBtn(): string {
    return MeetingStrings.isEn() ? 'Share Console' : '共享控制台';
  }

  public static rotateBtn(): string {
    return MeetingStrings.isEn() ? 'Rotate' : '旋转';
  }

  public static moreSheetTitle(): string {
    return MeetingStrings.isEn() ? 'More Meeting Actions' : '更多会中操作';
  }

  public static moreRendererSummary(activeSurfaces: number): string {
    return MeetingStrings.isEn()
      ? `GLES2 Zero-Copy Ready · ${activeSurfaces} bound surfaces`
      : `GLES2 零拷贝就绪 · 绑定画面 ${activeSurfaces} 路`;
  }

  public static moreRendererFrames(hwFrames: number, cpuFrames: number, droppedFrames: number): string {
    return MeetingStrings.isEn()
      ? `Zero-copy ${hwFrames} frames · GPU I420 ${cpuFrames} frames · Dropped ${droppedFrames}`
      : `零拷贝 ${hwFrames} 帧 · GPU I420 ${cpuFrames} 帧 · 丢弃 ${droppedFrames} 帧`;
  }

  public static moreParticipantsTile(count: number): string {
    return MeetingStrings.isEn() ? `Participants (${count})` : `参会人 (${count})`;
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
    return MeetingStrings.isEn() ? 'AI Copilot & Minutes' : 'AI 助手与纪要';
  }

  public static moreAnnotationTile(): string {
    return MeetingStrings.isEn() ? 'Screen Annotation' : '屏幕批注';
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
    return MeetingStrings.isEn() ? 'Local recording ready to export (.wav)' : '已完成本地录音，可导出保存 (.wav)';
  }

  public static moreAudioOutputTile(routeLabel: string): string {
    return MeetingStrings.isEn() ? `Audio: ${routeLabel}` : `播放：${routeLabel}`;
  }

  public static moreTelemetryTile(): string {
    return MeetingStrings.isEn() ? 'A/V Statistics' : '音视频统计';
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
    return MeetingStrings.isEn() ? 'Share Console' : '共享观看台';
  }

  public static morePipTile(): string {
    return MeetingStrings.isEn() ? 'Picture-in-Picture' : '画中画';
  }

  public static moreSwitchCameraTile(): string {
    return MeetingStrings.isEn() ? 'Flip Camera' : '切换镜头';
  }

  public static moreDtmfTile(): string {
    return MeetingStrings.isEn() ? 'SIP Dialpad' : 'SIP 拨号';
  }

  public static moreE2eeRecoverTile(): string {
    return MeetingStrings.isEn() ? 'Recover Key' : '重输共享密钥';
  }

  public static moreSettingsTile(): string {
    return MeetingStrings.isEn() ? 'Meeting Settings' : '会中设置';
  }

  public static remoteHandRaised(name: string, count: number): string {
    if (count === 1) return MeetingStrings.isEn() ? `${name} raised a hand · View participants` : `${name} 举手请求发言 · 查看成员`;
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
    return MeetingStrings.isEn() ? `Hands raised: ${count}` : `${count} 人举手`;
  }

  public static handRaisedTopBadge(): string {
    return MeetingStrings.isEn() ? 'Hand Up' : '已举手';
  }

  public static participantsTile(): string {
    return MeetingStrings.isEn() ? 'Participants & Moderation' : '参会成员与会控';
  }

  public static audioRouteTile(): string {
    return MeetingStrings.isEn() ? 'Audio Output Route' : '音频输出路由';
  }

  public static shareProtectionTile(): string {
    return MeetingStrings.isEn() ? 'Share Protection & Privacy' : '共享隐私与保护设置';
  }

  public static shareConsoleTile(): string {
    return MeetingStrings.isEn() ? 'Open Share Console' : '打开屏幕共享控制台';
  }

  public static switchCameraTile(): string {
    return MeetingStrings.isEn() ? 'Flip Camera' : '切换前后摄像头';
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
    return MeetingStrings.isEn() ? 'Voice Only Mode Active — video rendering paused' : '纯语音模式运行中 — 已暂停视频流渲染';
  }

  public static minutesTile(): string {
    return MeetingStrings.isEn() ? 'Live Captions & AI Minutes' : '实时字幕与 AI 纪要';
  }

  public static e2eeRecoverTile(): string {
    return MeetingStrings.isEn() ? 'Recover E2EE Key' : '端到端加密密钥恢复';
  }

  public static audioRouteSheetTitle(): string {
    return MeetingStrings.isEn() ? 'Select Audio Route' : '选择音频输出设备';
  }

  public static e2eeSheetTitle(): string {
    return MeetingStrings.isEn() ? 'E2EE Key Recovery' : '端到端加密密钥恢复';
  }

  public static e2eeSheetHint(): string {
    return MeetingStrings.isEn()
      ? 'Enter the shared meeting passphrase to re-derive frame encryption keys.'
      : '输入会议预设口令重新派生媒体帧加密密钥，用于处理重连后的解密校验异常。';
  }

  public static e2eeInputPlaceholder(): string {
    return MeetingStrings.isEn() ? 'Passphrase...' : '输入加密口令...';
  }

  public static e2eeSubmit(): string {
    return MeetingStrings.isEn() ? 'Apply Recovery Key' : '验证并恢复密钥';
  }

  public static e2eeSuccess(): string {
    return MeetingStrings.isEn() ? 'Key epoch refreshed' : '密钥纪元已更新';
  }

  public static e2eeFailed(): string {
    return MeetingStrings.isEn() ? 'Empty or invalid passphrase' : '口令不能为空或密钥派生失败';
  }

  public static leaveSheetTitle(): string {
    return MeetingStrings.isEn() ? 'Leave Meeting?' : '离开或结束会议';
  }

  public static leaveSheetSubtitle(): string {
    return MeetingStrings.isEn()
      ? 'You can leave only yourself or end the room for everyone if you are host.'
      : '你可以仅自己退出会议，或作为主持人一键结束全体成员会议。';
  }

  public static leaveOnly(): string {
    return MeetingStrings.isEn() ? 'Leave Only' : '仅自己离开';
  }

  public static endForAll(): string {
    return MeetingStrings.isEn() ? 'End Meeting for All' : '全员结束会议';
  }

  public static cancel(): string {
    return MeetingStrings.isEn() ? 'Cancel' : '取消';
  }

  public static participantsTitle(): string {
    return MeetingStrings.isEn() ? 'Participants' : '参会成员';
  }

  public static muteAll(): string {
    return MeetingStrings.isEn() ? 'Mute All' : '全体静音';
  }

  public static unmuteAll(): string {
    return MeetingStrings.isEn() ? 'Unmute All' : '解除全员静音';
  }

  public static hostBadge(): string {
    return MeetingStrings.isEn() ? 'Host' : '主持人';
  }

  public static youBadge(): string {
    return MeetingStrings.isEn() ? 'You' : '我';
  }

  public static handRaisedBadge(): string {
    return MeetingStrings.isEn() ? 'Hand' : '举手';
  }

  public static muteOne(): string {
    return MeetingStrings.isEn() ? 'Mute' : '静音';
  }

  public static spotlightOne(): string {
    return MeetingStrings.isEn() ? 'Spotlight' : '焦点';
  }

  public static removeOne(): string {
    return MeetingStrings.isEn() ? 'Remove' : '移除';
  }

  public static chatTitle(): string {
    return MeetingStrings.isEn() ? 'Meeting Chat' : '会议群聊';
  }

  public static chatCountBadge(count: number): string {
    return MeetingStrings.isEn() ? `${count}` : `${count} 条`;
  }

  public static chatCloseBtn(): string {
    return MeetingStrings.isEn() ? 'Close' : '关闭';
  }

  public static chatEmpty(): string {
    return MeetingStrings.isEn() ? 'No messages yet' : '暂无聊天消息，发一条打个招呼吧';
  }

  public static chatInputPlaceholder(): string {
    return MeetingStrings.isEn() ? 'Send message to room...' : '发送消息给参会成员...';
  }

  public static attachFile(): string {
    return MeetingStrings.isEn() ? 'File' : '文件';
  }

  public static send(): string {
    return MeetingStrings.isEn() ? 'Send' : '发送';
  }

  public static minutesSheetTitle(): string {
    return MeetingStrings.isEn() ? 'Live Captions & AI Minutes' : '实时转写与 AI 会议纪要';
  }

  public static captionsToggle(enabled: boolean): string {
    if (MeetingStrings.isEn()) {
      return enabled ? 'Captions: ON' : 'Captions: OFF';
    }
    return enabled ? '实时字幕：开启' : '实时字幕：关闭';
  }

  public static generateMinutes(): string {
    return MeetingStrings.isEn() ? 'Generate AI Minutes' : '生成 AI 会议纪要';
  }

  public static generatingMinutes(): string {
    return MeetingStrings.isEn() ? 'Summarizing...' : '正在总结纪要...';
  }

  public static transcriptsEmpty(): string {
    return MeetingStrings.isEn() ? 'Turn on captions to stream live speech segments' : '开启实时字幕后，会议发言转写将在此实时滚动呈现';
  }

  public static selectedRouteBadge(): string {
    return MeetingStrings.isEn() ? 'Active' : '当前';
  }

  public static privateBadge(): string {
    return MeetingStrings.isEn() ? 'Private' : '私聊';
  }

  public static messageRecalled(): string {
    return MeetingStrings.isEn() ? 'Message recalled' : '该消息已撤回';
  }

  public static recallAction(): string {
    return MeetingStrings.isEn() ? 'Recall' : '撤回';
  }

  public static transferFailedLabel(): string {
    return MeetingStrings.isEn() ? 'Transfer failed' : '传输失败';
  }

  public static attachmentOpenBtn(): string {
    return MeetingStrings.isEn() ? 'Preview' : '预览';
  }

  public static attachmentSaveBtn(): string {
    return MeetingStrings.isEn() ? 'Save As' : '另存为';
  }

  public static attachmentSavedToast(name: string): string {
    return MeetingStrings.isEn() ? `Saved: ${name}` : `已保存：${name}`;
  }

  public static layoutLabel(mode: string): string {
    if (mode === 'pip') {
      return MeetingStrings.isEn() ? 'PiP' : '画中画';
    }
    if (mode === 'speaker') {
      return MeetingStrings.isEn() ? 'Speaker' : '演讲者';
    }
    return MeetingStrings.isEn() ? 'Grid' : '宫格';
  }

  public static manualPipBtn(): string {
    return MeetingStrings.isEn() ? 'Float' : '小窗';
  }

  public static landscapeBtn(locked: boolean): string {
    if (MeetingStrings.isEn()) {
      return locked ? 'Portrait' : 'Landscape';
    }
    return locked ? '退横屏' : '横屏';
  }

  public static copiedMeetingIdToast(id: string): string {
    return MeetingStrings.isEn() ? `Copied meeting ID: ${id}` : `已复制会议号：${id}`;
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
    return MeetingStrings.isEn() ? 'Export Local Recording (.wav)' : '导出本地会议录音 (.wav)';
  }

  public static recordingSavedToast(): string {
    return MeetingStrings.isEn() ? 'Recording exported' : '录音已成功导出';
  }

  public static noRecordingAvailableToast(): string {
    return MeetingStrings.isEn() ? 'No recorded WAV file available yet' : '暂无可导出的本地录音文件';
  }

  public static pinBadge(): string {
    return MeetingStrings.isEn() ? 'PIN' : '已固定';
  }

  public static jumpPage(): string {
    return MeetingStrings.isEn() ? 'Go to page' : '跳转到页';
  }

  public static pageAction(forward: boolean): string {
    return MeetingStrings.isEn() ? (forward ? 'Next page' : 'Previous page') : (forward ? '下一页' : '上一页');
  }

  public static pageIndicator(page: number, total: number): string {
    return MeetingStrings.isEn() ? `Page ${page}/${total}` : `第 ${page}/${total} 页`;
  }

  public static chatEveryoneOption(): string {
    return MeetingStrings.isEn() ? 'Everyone' : '所有人';
  }

  public static chatRecipientPrefix(name: string): string {
    return MeetingStrings.isEn() ? `To: ${name}` : `发送给：${name}`;
  }

  public static qosDrawerTitle(): string {
    return MeetingStrings.isEn() ? 'Network & Media Telemetry' : '网络质量与媒体遥测';
  }

  public static qosTabOverview(): string {
    return MeetingStrings.isEn() ? 'Network' : '网络';
  }

  public static qosTabVideo(): string {
    return MeetingStrings.isEn() ? 'Video' : '视频详情';
  }

  public static qosTabAudio(): string {
    return MeetingStrings.isEn() ? 'Audio' : '音频详情';
  }

  public static qosTabDiagnostics(): string {
    return MeetingStrings.isEn() ? 'Render / Diagnostics' : '渲染与诊断';
  }

  public static qosTabFrameTrace(): string {
    return MeetingStrings.isEn() ? 'Frame Trace' : '同帧追踪';
  }

  public static ftTitle(): string {
    return MeetingStrings.isEn() ? 'Sampled Frame Trace' : '同帧抽样追踪';
  }

  public static ftModeOff(): string {
    return MeetingStrings.isEn() ? 'Off' : '关闭';
  }

  public static ftModeNormal(): string {
    return MeetingStrings.isEn() ? 'Normal (1 Hz)' : '常规 (1 Hz)';
  }

  public static ftModeDiagnostic(): string {
    return MeetingStrings.isEn() ? 'Diag (5 Hz · 30s)' : '诊断 (5 Hz · 30秒)';
  }

  public static ftModeDiagRem(seconds: number): string {
    return MeetingStrings.isEn() ? `Diag ${seconds}s` : `诊断 ${seconds}秒`;
  }

  public static ftRefresh(): string {
    return MeetingStrings.isEn() ? 'Refresh' : '刷新';
  }

  public static ftOffHint(): string {
    return MeetingStrings.isEn()
      ? 'Frame trace is off. No TX sampling or packet trailers run in the background.'
      : '同帧追踪已关闭，后台零发端抽样与零包尾开销。';
  }

  public static ftPlatformHint(): string {
    return MeetingStrings.isEn()
      ? 'HarmonyOS 6.0.0(20) measures up to EGL submit (T01→T19); without a native display presentation timestamp API, T20 stays unavailable (never fabricated).'
      : 'HarmonyOS 6.0.0(20) 当前实测至 EGL 提交终点 (T01→T19)；因无系统确认上屏时间戳接口，T20 保持不可用（绝不捏造）。';
  }

  public static ftGateLabel(): string {
    return MeetingStrings.isEn() ? 'Trailer gate' : '包尾门控';
  }

  public static ftGateText(gate: string): string {
    if (gate === 'open') {
      return MeetingStrings.isEn() ? 'Open' : '已开启';
    }
    if (gate === 'open_sfu_verified') {
      return MeetingStrings.isEn() ? 'Open (SFU verified)' : '已开启（SFU 已验证）';
    }
    if (gate === 'blocked_no_local_trailer') {
      return MeetingStrings.isEn() ? 'Blocked: no local trailer' : '已阻断：本地包尾未开启';
    }
    if (gate === 'blocked_no_track_frame_id') {
      return MeetingStrings.isEn() ? 'Blocked: no frame ID' : '已阻断：轨未启用帧标识';
    }
    if (gate === 'blocked_no_capable_peer') {
      return MeetingStrings.isEn() ? 'Blocked: no capable peer' : '已阻断：无支持的对端';
    }
    if (gate === 'blocked_mixed_client') {
      return MeetingStrings.isEn() ? 'Blocked: mixed clients' : '已阻断：混部未验证剥离';
    }
    return MeetingStrings.isEn() ? 'Disabled' : '已禁用';
  }

  public static ftGateHint(gate: string): string {
    if (gate === 'open') {
      return MeetingStrings.isEn()
        ? 'Trailer gate is open; sampled frames carry cross-peer frame IDs.'
        : '包尾门控已开启；抽样帧正在携带跨端帧标识。';
    }
    if (gate === 'open_sfu_verified') {
      return MeetingStrings.isEn()
        ? 'Trailer gate is open (mixed-client SFU stripping verified).'
        : '包尾门控已开启（已验证混部 SFU 剥离能力）。';
    }
    if (gate === 'blocked_no_local_trailer') {
      return MeetingStrings.isEn()
        ? 'Local packet trailer was disabled when joining this room. Enable tracing and rejoin to tag TX/RX frames.'
        : '本次入会未启用本地包尾。如需标记收发抽样帧，请在开启追踪后重新入会。';
    }
    if (gate === 'blocked_no_track_frame_id') {
      return MeetingStrings.isEn()
        ? 'No unmuted local video track publishes frame_id metadata yet.'
        : '当前无未静音且启用 frame_id 的本地视频轨。';
    }
    if (gate === 'blocked_no_capable_peer') {
      return MeetingStrings.isEn()
        ? 'Waiting for a peer advertising cohavora.telemetry.ft.v1 support.'
        : '正在等待对端通告支持 cohavora.telemetry.ft.v1。';
    }
    if (gate === 'blocked_mixed_client') {
      return MeetingStrings.isEn()
        ? 'Mixed-client room blocked until SFU trailer stripping is verified.'
        : '混部房间暂未验证 SFU 剥离能力，已安全阻断。';
    }
    return MeetingStrings.isEn()
      ? 'Tracing is off; packet trailers and sampler queues are idle.'
      : '追踪已关闭；包尾发送与抽样队列处于空闲状态。';
  }

  public static ftTrailerStripped(): string {
    return MeetingStrings.isEn()
      ? 'Warning: SFU or forwarding path appears to strip packet trailers on this track.'
      : '警告：检测到 SFU 或转发链路疑似剥离了该轨道的包尾。';
  }

  public static ftClockLabel(): string {
    return MeetingStrings.isEn() ? 'Clock sync' : '跨端校时';
  }

  public static ftClockWaiting(): string {
    return MeetingStrings.isEn() ? 'Waiting' : '等待对端';
  }

  public static ftClockText(state: string): string {
    if (state === 'valid') {
      return MeetingStrings.isEn() ? 'Valid' : '有效';
    }
    if (state === 'warming_up') {
      return MeetingStrings.isEn() ? 'Warming up' : '预热中';
    }
    if (state === 'uncertain') {
      return MeetingStrings.isEn() ? 'Uncertain' : '约';
    }
    if (state === 'stale') {
      return MeetingStrings.isEn() ? 'Stale' : '已过期';
    }
    return MeetingStrings.isEn() ? 'Invalid' : '无效';
  }

  public static ftClockNotValidHint(stateText: string, samples: number): string {
    return MeetingStrings.isEn()
      ? `Clock sync is ${stateText} (${samples} samples); one-way network and E2E totals stay unavailable until Valid.`
      : `当前跨端校时为「${stateText}」（样本 ${samples} 个）；达到「有效」前单向网络耗时与端到端总耗时保持不可用。`;
  }

  public static ftE2eSubmit(): string {
    return MeetingStrings.isEn() ? 'T01→T19 Submit' : 'T01→T19 提交';
  }

  public static ftE2eDisplay(): string {
    return MeetingStrings.isEn() ? 'T01→T20 Display' : 'T01→T20 上屏';
  }

  public static ftPresentDelta(): string {
    return MeetingStrings.isEn() ? 'T19→T20 Present' : 'T19→T20 呈现';
  }

  public static ftStagesTitle(): string {
    return MeetingStrings.isEn() ? 'Per-stage percentiles (P50 / P95 / P99)' : '分阶段百分位耗时 (P50 / P95 / P99)';
  }

  public static ftNoSumNote(): string {
    return MeetingStrings.isEn()
      ? 'Independent per-stage percentiles; do not sum stage medians or combine with rolling-window averages.'
      : '各阶段分位数值独立统计，请勿相加，亦勿与滚动窗口平均值混算。';
  }

  public static qosUnavailable(): string {
    return MeetingStrings.isEn() ? 'Unavailable' : '不可用';
  }

  public static ftKindText(kind: string, hasSamples: boolean): string {
    if (!hasSamples) {
      return MeetingStrings.isEn() ? 'Unavailable' : '不可用';
    }
    if (kind === 'measured') {
      return MeetingStrings.isEn() ? 'Measured' : '实测';
    }
    if (kind === 'estimated_native_presentation') {
      return MeetingStrings.isEn() ? 'Native presentation est.' : '原生上屏估算';
    }
    if (kind === 'estimated') {
      return MeetingStrings.isEn() ? 'Estimated (clock-synced)' : '跨端校时估算';
    }
    return MeetingStrings.isEn() ? 'Unavailable' : '不可用';
  }

  public static ftStageLabel(stageKey: string): string {
    if (stageKey === 'rtcPreprocessUs') {
      return MeetingStrings.isEn() ? 'RTC preprocess (T01→T03)' : 'RTC 前处理 (T01→T03)';
    }
    if (stageKey === 'encoderWaitUs') {
      return MeetingStrings.isEn() ? 'Encoder wait (T03→T04)' : '编码等待 (T03→T04)';
    }
    if (stageKey === 'encodeUs') {
      return MeetingStrings.isEn() ? 'Encode (T04→T05)' : '编码 (T04→T05)';
    }
    if (stageKey === 'encodeToTrailerUs') {
      return MeetingStrings.isEn() ? 'Encode → trailer (T05→T06)' : '编码输出→包尾 (T05→T06)';
    }
    if (stageKey === 'trailerToFirstRtpUs') {
      return MeetingStrings.isEn() ? 'Trailer → first RTP (T06→T07)' : '包尾→RTP首发 (T06→T07)';
    }
    if (stageKey === 'networkOneWayUs') {
      return MeetingStrings.isEn() ? 'Network one-way (T07→T09)' : '单向网络传输 (T07→T09)';
    }
    if (stageKey === 'rxSpanUs') {
      return MeetingStrings.isEn() ? 'RX packet span (T09→T10)' : '收包跨度 (T09→T10)';
    }
    if (stageKey === 'lastRtpToTrailerUs') {
      return MeetingStrings.isEn() ? 'Last RTP → trailer (T10→T11)' : '末包→解包尾 (T10→T11)';
    }
    if (stageKey === 'trailerToDecodeUs') {
      return MeetingStrings.isEn() ? 'Trailer → decode (T11→T13)' : '解包尾→解码开始 (T11→T13)';
    }
    if (stageKey === 'decodeUs') {
      return MeetingStrings.isEn() ? 'Decode (T13→T14)' : '解码 (T13→T14)';
    }
    if (stageKey === 'decodeDeliveryUs') {
      return MeetingStrings.isEn() ? 'Decode delivery (T14→T15)' : '解码交付 (T14→T15)';
    }
    if (stageKey === 'renderQueueUs') {
      return MeetingStrings.isEn() ? 'Render queue (T15→T17)' : '渲染队列 (T15→T17)';
    }
    if (stageKey === 'rxTrailerToSubmitUs') {
      return MeetingStrings.isEn() ? 'RX trailer → submit (T11→T19)' : '收端解包尾→提交 (T11→T19)';
    }
    if (stageKey === 'submitToDisplayUs') {
      return MeetingStrings.isEn() ? 'Submit → display (T19→T20)' : '提交→系统上屏 (T19→T20)';
    }
    if (stageKey === 'e2eCaptureToSubmitUs') {
      return MeetingStrings.isEn() ? 'E2E capture → submit (T01→T19)' : '端到端 采集→提交 (T01→T19)';
    }
    if (stageKey === 'e2eCaptureToDisplayUs') {
      return MeetingStrings.isEn() ? 'E2E capture → display (T01→T20)' : '端到端 采集→上屏 (T01→T20)';
    }
    return stageKey;
  }

  public static ftCountersTitle(): string {
    return MeetingStrings.isEn() ? 'Counters & latest frame' : '计数统计与最新样本帧';
  }

  public static ftTxSent(): string {
    return MeetingStrings.isEn() ? 'TX sent' : '发端已发';
  }

  public static ftRxMatched(): string {
    return MeetingStrings.isEn() ? 'RX matched / trailers' : '收端配对 / 包尾';
  }

  public static ftMissing(): string {
    return MeetingStrings.isEn() ? 'Missing (trailer/TX/expired)' : '缺失 (缺包尾/缺TX/超时)';
  }

  public static ftDropped(): string {
    return MeetingStrings.isEn() ? 'Drops (ovw/cap/budget/pool)' : '丢弃 (覆盖/容量/预算/池满)';
  }

  public static ftPresCounts(): string {
    return MeetingStrings.isEn() ? 'Presentation counts' : '上屏反馈状态计数';
  }

  public static ftLatestFrame(): string {
    return MeetingStrings.isEn() ? 'Latest frame' : '最新样本帧';
  }

  public static ftPresStatusText(status: string): string {
    if (status === 'confirmed') {
      return MeetingStrings.isEn() ? 'Confirmed' : '已确认';
    }
    if (status === 'pending') {
      return MeetingStrings.isEn() ? 'Pending' : '待确认';
    }
    if (status === 'superseded') {
      return MeetingStrings.isEn() ? 'Superseded' : '已覆盖';
    }
    if (status === 'disjoint') {
      return MeetingStrings.isEn() ? 'Disjoint' : '时间轴重置';
    }
    if (status === 'occluded') {
      return MeetingStrings.isEn() ? 'Occluded' : '被遮挡';
    }
    if (status === 'timeout') {
      return MeetingStrings.isEn() ? 'Timeout' : '超时';
    }
    if (status === 'reset') {
      return MeetingStrings.isEn() ? 'Reset' : '重置清除';
    }
    return MeetingStrings.isEn() ? 'Unsupported' : '不支持';
  }

  public static ftUnavailableNote(): string {
    return MeetingStrings.isEn()
      ? 'Unavailable without estimation (never fabricated): camera sensor exposure, pacer/NIC egress, SFU up/down split, exclusive jitter buffer, GPU execution, display photons.'
      : '以下环节无可用实测途径，保持空缺（绝不捏造）：摄像头传感器曝光、Pacer/网卡出线、SFU 上下行拆分、Jitter Buffer 独占耗时、GPU 实际执行、显示器发光。';
  }

  public static ftNoTracks(): string {
    return MeetingStrings.isEn() ? 'Waiting for remote video track samples.' : '暂无远端视频轨道同帧样本。';
  }

  public static ftTrackedSuffix(): string {
    return MeetingStrings.isEn() ? ' (tracked)' : ' (已订阅追踪)';
  }

  public static qosExportDiagnosticsBtn(): string {
    return MeetingStrings.isEn() ? 'Export Redacted Diagnostics (.json)' : '导出脱敏诊断包 (.json)';
  }

  public static qosDiagnosticsSavedToast(): string {
    return MeetingStrings.isEn() ? 'Diagnostics JSON exported' : '诊断包已成功导出';
  }

  public static qosTrendHeader(): string {
    return MeetingStrings.isEn() ? '60-second bitrate trend (kbps)' : '近 60 秒上下行码率趋势（kbps）';
  }

  public static qosRttTrendHeader(): string {
    return MeetingStrings.isEn() ? '60-second round-trip time trend (ms)' : '近 60 秒 RTT 往返延迟趋势（ms）';
  }

  public static qosWaitingForSamples(): string {
    return MeetingStrings.isEn() ? 'Waiting for at least two samples' : '采样积累中（至少需要 2 个点）';
  }

  public static qosTrendPeak(value: number, unit: string): string {
    return MeetingStrings.isEn() ? `Peak: ${value} ${unit}` : `峰值 ${value} ${unit}`;
  }

  public static qosSamplingHint(): string {
    return MeetingStrings.isEn() ? 'Live samples · up to 60 seconds of history' : '实时采样 · 保留最近 60 秒趋势';
  }

  public static qosSamples(count: number): string {
    return MeetingStrings.isEn() ? `${count} samples` : `${count} 个采样点`;
  }

  public static qosQualityLabel(tier: number): string {
    if (tier < 0) {
      return MeetingStrings.isEn() ? 'Unknown' : '未知';
    }
    const labels: Array<string> = MeetingStrings.isEn() ? ['Excellent', 'Good', 'Fair', 'Poor', 'Critical'] :
      ['极佳', '良好', '一般', '较差', '很差'];
    return labels[tier] ?? (MeetingStrings.isEn() ? 'Unknown' : '未知');
  }

  public static qosBitrateLegend(up: number, down: number): string {
    return MeetingStrings.isEn() ? `Green: up ${up} kbps · Blue: down ${down} kbps` :
      `绿线：上行 ${up} kbps · 蓝线：下行 ${down} kbps`;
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
    if (reason === 'warming_up') return en ? 'Warming up' : '预热采样中';
    if (reason === 'no_samples') return en ? 'No samples' : '暂无样本';
    if (reason === 'counter_reset') return en ? 'Counters reset' : '计数器已重置';
    if (reason === 'expired') return en ? 'Expired' : '已过期';
    if (reason === 'unsupported') return en ? 'Unsupported' : '当前不支持';
    if (reason === 'quantized_zero') return en ? '< 1 ms (coarse)' : '< 1 ms（粗粒度归零）';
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
    return MeetingStrings.isEn() ? 'Captions & Minutes' : '字幕与纪要';
  }

  public static tabAiCopilot(): string {
    return MeetingStrings.isEn() ? 'AI Copilot' : 'AI 助手';
  }

  public static roomAgentBtn(mode: string): string {
    if (mode === 'room_agent') {
      return MeetingStrings.isEn() ? 'Room Agent: ON' : '共享字幕代理：已开';
    }
    if (mode === 'conflict') {
      return MeetingStrings.isEn() ? 'Take Over Agent' : '接管字幕代理';
    }
    if (mode === 'starting') {
      return MeetingStrings.isEn() ? 'Starting Agent...' : '启动代理中...';
    }
    return MeetingStrings.isEn() ? 'Room Agent' : '共享字幕代理';
  }

  public static translationToggle(enabled: boolean, targetLang: string): string {
    if (MeetingStrings.isEn()) {
      return enabled ? `Translate -> ${targetLang || 'zh-CN'}` : 'Translate: OFF';
    }
    return enabled ? `翻译 -> ${targetLang || 'zh-CN'}` : '双语翻译：关';
  }

  public static minutesSummaryLabel(): string {
    return MeetingStrings.isEn() ? 'Summary' : '会议摘要';
  }

  public static minutesKeyPointsLabel(): string {
    return MeetingStrings.isEn() ? 'Key Points' : '核心要点';
  }

  public static minutesDecisionsLabel(): string {
    return MeetingStrings.isEn() ? 'Decisions' : '关键结论';
  }

  public static minutesActionsLabel(): string {
    return MeetingStrings.isEn() ? 'Action Items' : '待办事项';
  }

  public static exportMinutesMdBtn(): string {
    return MeetingStrings.isEn() ? 'Export Markdown (.md)' : '导出纪要 (.md)';
  }

  public static minutesExportedToast(): string {
    return MeetingStrings.isEn() ? 'Minutes Markdown saved' : '会议纪要已导出';
  }

  public static copilotEmptyHint(): string {
    return MeetingStrings.isEn()
      ? 'Ask Copilot to summarize discussions, inspect participants, adjust settings, or prepare meeting actions.'
      : '向 AI 助手提问以总结会议要点、查询参会者/日程/联系人，或发起需确认的会控操作。';
  }

  public static copilotInputPlaceholder(): string {
    return MeetingStrings.isEn() ? 'Ask AI Copilot anything...' : '向 AI 助手提问或下达指令...';
  }

  public static copilotSendBtn(): string {
    return MeetingStrings.isEn() ? 'Send' : '发送';
  }

  public static copilotCancelBtn(): string {
    return MeetingStrings.isEn() ? 'Stop' : '中断';
  }

  public static copilotClearBtn(): string {
    return MeetingStrings.isEn() ? 'Clear' : '清空';
  }

  public static copilotUserLabel(): string {
    return MeetingStrings.isEn() ? 'You' : '我';
  }

  public static copilotAssistantLabel(): string {
    return MeetingStrings.isEn() ? 'Copilot' : 'AI 助手';
  }

  public static copilotErrorLabel(): string {
    return MeetingStrings.isEn() ? 'Error' : '提示';
  }

  public static copilotConfirmBtn(): string {
    return MeetingStrings.isEn() ? 'Confirm & Execute' : '确认执行';
  }

  public static copilotRejectBtn(): string {
    return MeetingStrings.isEn() ? 'Reject' : '取消操作';
  }

  public static copilotActionStatusLabel(status: string): string {
    if (status === 'executed') {
      return MeetingStrings.isEn() ? 'Executed' : '已执行';
    }
    if (status === 'rejected') {
      return MeetingStrings.isEn() ? 'Rejected' : '已拒绝';
    }
    if (status === 'failed') {
      return MeetingStrings.isEn() ? 'Failed' : '执行失败';
    }
    return MeetingStrings.isEn() ? 'Pending Confirmation' : '待确认';
  }

  public static captionDisplayLabel(): string {
    return MeetingStrings.isEn() ? 'Mode' : '显示';
  }

  public static captionModeBilingual(): string {
    return MeetingStrings.isEn() ? 'Bilingual' : '双语';
  }

  public static captionModeTranslatedOnly(): string {
    return MeetingStrings.isEn() ? 'Translated' : '仅译文';
  }

  public static captionModeOriginalOnly(): string {
    return MeetingStrings.isEn() ? 'Original' : '仅原文';
  }

  public static shareContentHiddenBanner(): string {
    return AppStrings.get('share_content_hidden_banner');
  }

  public static shareContentHiddenPill(): string {
    return MeetingStrings.isEn() ? 'Hidden' : '画面已隐藏';
  }

  public static shareSwitchSourceUnsupportedToast(): string {
    return MeetingStrings.isEn() ? 'Source switching is not active right now' : '当前共享源暂不支持切换';
  }

  public static aiNotConfiguredGuide(): string {
    return AppStrings.get('assistant_not_configured');
  }

  public static openAiSettingsBtn(): string {
    return MeetingStrings.isEn() ? 'AI Settings' : 'AI 设置';
  }

  public static copilotPanelTitle(): string {
    return MeetingStrings.isEn() ? 'In-Meeting AI Copilot' : '会中 AI 助手';
  }

  public static copilotExportedToast(): string {
    return MeetingStrings.isEn() ? 'Copilot conversation copied as Markdown' : 'AI 对话已复制为 Markdown';
  }

  public static dtmfTileTitle(): string {
    return MeetingStrings.isEn() ? 'SIP Dialpad (DTMF)' : 'SIP 拨号盘 (DTMF)';
  }

  public static dtmfSheetTitle(): string {
    return MeetingStrings.isEn() ? 'SIP DTMF Keypad' : 'SIP DTMF 拨号盘';
  }

  public static dtmfE2eeBlocked(): string {
    return MeetingStrings.isEn()
      ? 'DTMF signaling is disabled in end-to-end encrypted meetings.'
      : '端到端加密会议中不支持发送 DTMF 拨号信号。';
  }

  public static dtmfNoSipParticipant(): string {
    return MeetingStrings.isEn()
      ? 'No remote SIP phone participant in this meeting. Keypad is disabled.'
      : '当前会议暂无远端 SIP 电话参会端，拨号按键已禁用。';
  }

  public static dtmfBoundTargetLabel(name: string): string {
    return MeetingStrings.isEn() ? `Target SIP endpoint: ${name}` : `目标 SIP 参会端：${name}`;
  }

  public static dtmfSelectTargetLabel(): string {
    return MeetingStrings.isEn() ? 'Select Target SIP Endpoint' : '选择目标 SIP 参会端';
  }

  public static dtmfSentToast(): string {
    return MeetingStrings.isEn() ? 'DTMF tone sent' : '已发送 DTMF 按键音';
  }

  public static dtmfFailedToast(): string {
    return MeetingStrings.isEn() ? 'Failed to send DTMF tone' : '发送 DTMF 按键失败';
  }

  public static dtmfExtendedToggle(shown: boolean): string {
    if (MeetingStrings.isEn()) {
      return shown ? 'Hide A–D Keys' : 'Show A–D Keys';
    }
    return shown ? '收起 A–D 键' : '展开 A–D 键';
  }

  public static dtmfClearBtn(): string {
    return MeetingStrings.isEn() ? 'Clear' : '清空';
  }

  public static dtmfEmptyHistory(): string {
    return MeetingStrings.isEn() ? 'Tap keypad digits to send RFC 4733 DTMF' : '点击数字按键发送 RFC 4733 DTMF 音频信号';
  }

  public static dtmfCloseBtn(): string {
    return MeetingStrings.isEn() ? 'Done' : '完成';
  }

  public static moreDanmakuTile(): string {
    return MeetingStrings.isEn() ? 'Danmaku' : '弹幕互动';
  }

  public static moreDanmakuToggleTile(visible: boolean): string {
    if (MeetingStrings.isEn()) {
      return visible ? 'Hide Danmaku' : 'Show Danmaku';
    }
    return visible ? '隐藏弹幕' : '显示弹幕';
  }

  public static morePollsTile(): string {
    return MeetingStrings.isEn() ? 'Polls' : '会议投票';
  }

  public static moreVideoEffectsTile(): string {
    return MeetingStrings.isEn() ? 'Effects' : '视频特效';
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
    if (MeetingStrings.isEn()) {
      return {
        composerTitle: 'Live Danmaku',
        inputPlaceholder: 'Send a live danmaku (up to 80 chars)…',
        sendLabel: 'Send',
        cooldownFormat: 'Wait {sec}s',
        sizeNormalLabel: 'Normal 20vp',
        sizeLargeLabel: 'Large 24vp',
        styleScrollLabel: 'Scroll',
        styleTopPinnedLabel: 'Top Pin',
        visibleOnLabel: 'Danmaku: On',
        visibleOffLabel: 'Danmaku: Off',
        policyEnabledLabel: 'Room Open',
        policyHostOnlyLabel: 'Host Only',
        disabledBannerLabel: 'Danmaku has been disabled by the host',
        hostOnlyBannerLabel: 'Only host / co-host can send danmaku',
        closeLabel: 'Hide'
      };
    }
    return {
      composerTitle: '弹幕互动',
      inputPlaceholder: '发送实时弹幕（最多 80 字）...',
      sendLabel: '发送',
      cooldownFormat: '冷却 {sec}s',
      sizeNormalLabel: '标准 20vp',
      sizeLargeLabel: '大字 24vp',
      styleScrollLabel: '滚动',
      styleTopPinnedLabel: '置顶',
      visibleOnLabel: '弹幕：开',
      visibleOffLabel: '弹幕：隐',
      policyEnabledLabel: '全员弹幕',
      policyHostOnlyLabel: '仅主持人',
      disabledBannerLabel: '主持人已关闭全房弹幕',
      hostOnlyBannerLabel: '当前仅主持人/联席主持人可发弹幕',
      closeLabel: '收起'
    };
  }

  public static pollUiStrings(): PollUiStrings {
    if (MeetingStrings.isEn()) {
      return {
        sheetTitle: 'Meeting Polls',
        newPollBtn: '+ New Poll',
        closeBtn: 'Close',
        emptyTitle: 'No Polls Yet',
        emptySubtitle: 'Polls launched by the host or co-host will appear here in real time',
        statusOpen: 'Open',
        statusClosed: 'Closed',
        statusPublished: 'Published',
        statusCancelled: 'Cancelled',
        statusArchived: 'Archived',
        singleChoiceBadge: 'Single',
        multipleChoiceBadge: 'Multiple',
        anonymousBadge: 'Anonymous',
        namedBadge: 'Named',
        visibilityLivePublic: 'Live Public',
        visibilityAfterVote: 'After Vote',
        visibilityHostUntilPublished: 'Host Until Published',
        votesUnit: 'votes',
        votersUnit: 'voters',
        creatorLabel: 'Created by ',
        hiddenCountsHint: 'Vote counts remain hidden until visibility conditions are met',
        myVoteBadge: 'Picked',
        submitVoteBtn: 'Vote',
        updateVoteBtn: 'Update Vote',
        votedBadge: 'Voted',
        actionCloseBtn: 'Close Poll',
        actionPublishBtn: 'Publish',
        actionUnpublishBtn: 'Unpublish',
        actionCancelBtn: 'Cancel',
        actionArchiveBtn: 'Archive',
        viewVotersBtn: 'Voters',
        backToPollsBtn: 'Back to polls',
        retryDetailBtn: 'Retry',
        loadMoreVotersBtn: 'Load more voters',
        loadingVotersLabel: 'Loading voters…',
        noVotersLabel: 'No voters recorded yet',
        exportJsonBtn: 'Export JSON',
        exportCsvBtn: 'Export CSV',
        exportSuccessPrefix: 'Exported to ',
        exportEmptyError: 'Nothing to export for this poll',
        exportFailedError: 'Failed to export poll results',
        createFormTitle: 'Create Poll',
        questionPlaceholder: 'Enter poll question…',
        optionPlaceholderPrefix: 'Option ',
        addOptionBtn: '+ Add Option',
        removeOptionBtn: 'Remove',
        choiceSingleLabel: 'Single Choice',
        choiceMultiLabel: 'Multiple Choice',
        anonymousToggleLabel: 'Anonymous Voting',
        minChoicesLabel: 'Minimum choices',
        maxChoicesLabel: 'Maximum choices',
        allowChangeToggleLabel: 'Allow Vote Change',
        publishOnCloseToggleLabel: 'Auto-Publish on Close',
        durationLabel: 'Duration',
        durationManualLabel: 'Manual',
        visibilitySectionLabel: 'Results Visibility',
        launchPollBtn: 'Launch Poll',
        cancelCreateBtn: 'Cancel',
        deadlinePrefix: 'Ends at '
      };
    }
    return {
      sheetTitle: '会议投票',
      newPollBtn: '+ 发起投票',
      closeBtn: '关闭',
      emptyTitle: '暂无会议投票',
      emptySubtitle: '主持人或联席主持人发起投票后，参会人可在此实时参与',
      statusOpen: '进行中',
      statusClosed: '已截止',
      statusPublished: '已公示',
      statusCancelled: '已作废',
      statusArchived: '已归档',
      singleChoiceBadge: '单选',
      multipleChoiceBadge: '多选',
      anonymousBadge: '匿名',
      namedBadge: '实名',
      visibilityLivePublic: '实时公开',
      visibilityAfterVote: '投票后可见',
      visibilityHostUntilPublished: '公示前仅主持人可见',
      votesUnit: '票',
      votersUnit: '人参与',
      creatorLabel: '发起人：',
      hiddenCountsHint: '票数暂不公开，待满足条件后展示',
      myVoteBadge: '已选',
      submitVoteBtn: '提交投票',
      updateVoteBtn: '修改投票',
      votedBadge: '已投票',
      actionCloseBtn: '结束投票',
      actionPublishBtn: '公布结果',
      actionUnpublishBtn: '停止公示',
      actionCancelBtn: '作废',
      actionArchiveBtn: '归档',
      viewVotersBtn: '实名明细',
      backToPollsBtn: '返回投票',
      retryDetailBtn: '重试',
      loadMoreVotersBtn: '加载更多投票人',
      loadingVotersLabel: '正在加载投票名单…',
      noVotersLabel: '暂无投票明细',
      exportJsonBtn: '导出 JSON',
      exportCsvBtn: '导出 CSV',
      exportSuccessPrefix: '已导出至 ',
      exportEmptyError: '当前投票暂无可导出内容',
      exportFailedError: '导出投票结果失败',
      createFormTitle: '发起新投票',
      questionPlaceholder: '输入投票主题或问题…',
      optionPlaceholderPrefix: '选项 ',
      addOptionBtn: '+ 添加选项',
      removeOptionBtn: '删除',
      choiceSingleLabel: '单选模式',
      choiceMultiLabel: '多选模式',
      anonymousToggleLabel: '匿名投票',
      minChoicesLabel: '最少选择项数',
      maxChoicesLabel: '最多选择项数',
      allowChangeToggleLabel: '允许修改投票',
      publishOnCloseToggleLabel: '结束时自动公示结果',
      durationLabel: '投票时长',
      durationManualLabel: '手动结束',
      visibilitySectionLabel: '结果可见范围',
      launchPollBtn: '发布投票',
      cancelCreateBtn: '取消',
      deadlinePrefix: '截止时间 '
    };
  }

  public static videoEffectsSheetStrings(): VideoEffectsSheetStrings {
    if (MeetingStrings.isEn()) {
      return {
        title: 'Video Effects & Plugins',
        closeBtn: 'Done',
        resetAllBtn: 'Reset All',
        tabBackground: 'Background',
        tabBeauty: 'Beauty',
        tabReshape: 'Reshape',
        tabPlugins: 'Plugins',
        vbgSectionTitle: 'Background & Presets',
        vbgPresetOff: 'Off',
        vbgPresetBlur: 'Blur',
        vbgPresetStudioBlue: 'Soft Studio',
        vbgPresetWarmOffice: 'Warm Office',
        vbgPresetMintGlass: 'Mint Glass',
        addCustomImageBtn: '+ Photo',
        removeCustomBtn: 'Remove',
        blurStrengthLabel: 'Background Blur',
        edgeFeatherLabel: 'Edge Feather',
        beautyEnableLabel: 'Skin Beauty',
        beautyResetBtn: 'Reset Beauty',
        beautySmooth: 'Skin Smooth',
        beautyWhiten: 'Brighten / Whiten',
        beautyRosiness: 'Rosiness',
        beautySharpen: 'Clarity Sharpen',
        beautyLutStrength: 'Color Filter (LUT)',
        reshapeEnableLabel: 'Facial Reshape (8-Dim)',
        reshapeResetBtn: 'Reset Reshape',
        reshapeSingleFaceHint: 'Primary speaker single-face lock (max_faces = 1)',
        reshapeSlimFace: 'Face Slim',
        reshapeJawSlim: 'V-Face Jaw',
        reshapeChinLength: 'Chin Length',
        reshapeEyeEnlarge: 'Eye Enlarge',
        reshapeNoseSlim: 'Nose Slim',
        reshapeMouthWidth: 'Mouth Shape',
        reshapeForehead: 'Forehead',
        reshapeBrowLift: 'Brow Lift',
        pluginsEmptyHint: 'No external video plugins loaded. Built-in pipeline active.',
        e2eeActiveBanner: 'E2EE Required: unsigned external plugins are blocked automatically.',
        e2eeBlockedBannerPrefix: 'Blocked in E2EE room: ',
        badgeBuiltin: 'Built-in',
        badgeSigned: 'Ed25519 Signed',
        badgeUnsigned: 'Unsigned',
        badgeE2eeBlocked: 'E2EE Blocked',
        badgeActive: 'Active',
        activateBtn: 'Enable',
        deactivateBtn: 'Disable',
        inspectSchemaBtn: 'Params',
        schemaSectionTitle: 'Dynamic Schema Controls',
        schemaEmptyHint: 'Select a plugin or tap Params to inspect schema properties.',
        pickImageFailed: 'Unable to import selected background image',
        compareOriginalLabel: 'Hold to Compare',
        compareOriginalActiveLabel: 'Original preview (background kept)',
        compareOriginalActivePlainLabel: 'Original preview',
        aiStatusRealModelLabel: 'AI Engine Ready',
        aiStatusDownloadingLabel: 'Downloading models…',
        aiStatusFallbackLabel: 'Basic mode (Tap to download)',
        previewCameraOffHint: 'Camera is off',
        previewEnableCameraBtn: 'Enable Camera Preview',
        previewPermissionDeniedHint: 'Camera permission is needed for live effect preview',
        previewGrantCameraBtn: 'Grant & Preview',
        switchCameraLabel: 'Switch Camera'
      };
    }
    return {
      title: '视频特效与动态插件',
      closeBtn: '完成',
      resetAllBtn: '全部重置',
      tabBackground: '虚拟背景',
      tabBeauty: '肤质美颜',
      tabReshape: '五官微调',
      tabPlugins: '插件列表',
      vbgSectionTitle: '背景模式与预设',
      vbgPresetOff: '关闭',
      vbgPresetBlur: '背景虚化',
      vbgPresetStudioBlue: '柔光影棚',
      vbgPresetWarmOffice: '暖色办公',
      vbgPresetMintGlass: '薄荷玻璃',
      addCustomImageBtn: '+ 自定义图',
      removeCustomBtn: '移除',
      blurStrengthLabel: '背景虚化强度',
      edgeFeatherLabel: '边缘引导羽化',
      beautyEnableLabel: '启用肤质美颜',
      beautyResetBtn: '重置美颜',
      beautySmooth: '精细磨皮',
      beautyWhiten: '自然美白',
      beautyRosiness: '气色红润',
      beautySharpen: '清晰锐化',
      beautyLutStrength: '滤镜调色 (LUT)',
      reshapeEnableLabel: '启用五官微调（8 维）',
      reshapeResetBtn: '重置微调',
      reshapeSingleFaceHint: '主讲人单脸锁定防路人误形变（max_faces = 1）',
      reshapeSlimFace: '瘦脸',
      reshapeJawSlim: 'V 脸窄颌',
      reshapeChinLength: '下巴调节',
      reshapeEyeEnlarge: '自然大眼',
      reshapeNoseSlim: '鼻翼收窄',
      reshapeMouthWidth: '唇形微调',
      reshapeForehead: '额头高度',
      reshapeBrowLift: '眉眼提升',
      pluginsEmptyHint: '暂无外部视频插件，当前运行内置开源零拷贝特效管线。',
      e2eeActiveBanner: '当前为强制 E2EE 会议，未签名外部插件已自动阻断。',
      e2eeBlockedBannerPrefix: '强制 E2EE 会议已拦截未签名插件：',
      badgeBuiltin: '内置',
      badgeSigned: 'Ed25519 已签名',
      badgeUnsigned: '未签名',
      badgeE2eeBlocked: 'E2EE 已阻断',
      badgeActive: '已启用',
      activateBtn: '启用',
      deactivateBtn: '停用',
      inspectSchemaBtn: '参数',
      schemaSectionTitle: '动态 Schema 参数面板',
      schemaEmptyHint: '点击插件右侧“参数”查看或调整声明式属性。',
      pickImageFailed: '导入自定义背景图失败',
      compareOriginalLabel: '长按对比原图',
      compareOriginalActiveLabel: '正在对比原图（背景保护保持开启）',
      compareOriginalActivePlainLabel: '正在对比原图',
      aiStatusRealModelLabel: 'AI 引擎就绪',
      aiStatusDownloadingLabel: '模型下载中…',
      aiStatusFallbackLabel: '基础模式（点击下载模型）',
      previewCameraOffHint: '摄像头未开启',
      previewEnableCameraBtn: '开启摄像头以预览',
      previewPermissionDeniedHint: '需要摄像头权限以实时预览特效',
      previewGrantCameraBtn: '授权并开启预览',
      switchCameraLabel: '切换摄像头'
    };
  }
}
