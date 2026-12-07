// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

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
    return MeetingStrings.isEn() ? 'Meeting Controls' : '更多会议功能';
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
    return MeetingStrings.isEn() ? 'Overview' : '网络概览';
  }

  public static qosTabVideo(): string {
    return MeetingStrings.isEn() ? 'Video' : '视频详情';
  }

  public static qosTabAudio(): string {
    return MeetingStrings.isEn() ? 'Audio' : '音频详情';
  }

  public static qosTabDiagnostics(): string {
    return MeetingStrings.isEn() ? 'Diagnostics' : '诊断日志';
  }

  public static qosExportDiagnosticsBtn(): string {
    return MeetingStrings.isEn() ? 'Export Redacted Diagnostics (.json)' : '导出脱敏诊断包 (.json)';
  }

  public static qosDiagnosticsSavedToast(): string {
    return MeetingStrings.isEn() ? 'Diagnostics JSON exported' : '诊断包已成功导出';
  }

  public static qosTrendHeader(): string {
    return MeetingStrings.isEn() ? '60s Throughput & Latency Trend (Up/Down kbps)' : '近 60 秒上下行码率与往返延迟曲线';
  }

  public static qosHardwareBadge(isHw: boolean): string {
    if (MeetingStrings.isEn()) {
      return isHw ? 'Hardware' : 'Software';
    }
    return isHw ? '硬件加速' : '软件编解';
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
}
