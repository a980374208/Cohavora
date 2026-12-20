// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

/**
 * Localized UI/diagnostic strings for core_media so business/media logic files
 * avoid inline language-code conditionals containing Chinese literals.
 */
export class CoreMediaStrings {
  private static isZh(): boolean {
    return AppStrings.currentLanguageCode() === 'zh';
  }

  public static mdRoleMe(): string {
    return CoreMediaStrings.isZh() ? '### 我' : '### You';
  }

  public static mdRoleError(): string {
    return CoreMediaStrings.isZh() ? '### 错误' : '### Error';
  }

  public static mdThinkingLabel(): string {
    return CoreMediaStrings.isZh() ? '思考过程' : 'Thinking';
  }

  public static slashSummaryLabel(): string {
    return CoreMediaStrings.isZh() ? '总结本场会议' : 'Summarize Meeting';
  }

  public static slashTranscriptLabel(): string {
    return CoreMediaStrings.isZh() ? '分析最近字幕' : 'Review Transcript';
  }

  public static slashDiagnoseLabel(): string {
    return CoreMediaStrings.isZh() ? '网络与媒体诊断' : 'Diagnose Network';
  }

  public static slashScheduleLabel(): string {
    return CoreMediaStrings.isZh() ? '查看或预约会议' : 'Schedule / Meetings';
  }

  public static slashPrefsLabel(): string {
    return CoreMediaStrings.isZh() ? '查看偏好设置' : 'Preferences';
  }

  public static slashAskLabel(): string {
    return CoreMediaStrings.isZh() ? '切换到仅问答模式' : 'Switch to Ask Mode';
  }

  public static slashAgentLabel(): string {
    return CoreMediaStrings.isZh() ? '切换到智能体模式' : 'Switch to Agent Mode';
  }

  public static slashClearLabel(): string {
    return CoreMediaStrings.isZh() ? '清空当前对话' : 'Clear Conversation';
  }

  public static followupConfirmLabel(): string {
    return CoreMediaStrings.isZh() ? '确认并执行' : 'Confirm & Execute';
  }

  public static followupConfirmPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '请立即调用工具执行上述确认的操作。'
      : 'Please proceed and call the tool now to execute the confirmed action.';
  }

  public static followupModifyLabel(): string {
    return CoreMediaStrings.isZh() ? '修改细节' : 'Modify Details';
  }

  public static followupModifyPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '请先按以下要求调整细节后再继续：'
      : 'Please adjust the details before proceeding: ';
  }

  public static resolveFollowupTemplate(templateId: string, arg: string): Array<string> | null {
    const zh: boolean = CoreMediaStrings.isZh();
    switch (templateId) {
      case 'tpl_continue_confirm':
        return [
          zh ? '确认并继续' : 'Confirm & continue',
          zh ? '好的，请继续执行上述操作。' : 'Yes, please proceed with the action.'
        ];
      case 'tpl_continue_modify_details':
        return [CoreMediaStrings.followupModifyLabel(), CoreMediaStrings.followupModifyPrompt()];
      case 'tpl_recover_retry_tool':
        return [
          zh ? '重新尝试' : 'Retry query',
          zh ? '请重新尝试上一次查询。' : 'Please retry the previous query.'
        ];
      case 'tpl_recover_e2ee_help':
        return [
          zh ? '如何授权加密会议' : 'How to authorize E2EE',
          zh ? '请说明如何在端到端加密会议中授权 AI 上下文共享。' : 'Explain how to authorize AI context sharing in an encrypted meeting.'
        ];
      case 'tpl_recover_load_more_schedule':
        return [
          zh ? '查看更多日程' : 'Show more meetings',
          zh ? '列出我更多即将开始的日程安排。' : 'List more of my upcoming scheduled meetings.'
        ];
      case 'tpl_schedule_view_conflicts':
        return [
          zh ? '查看冲突详情' : 'Inspect conflicts',
          arg.length > 0
            ? (zh ? `请列出日程中 ${arg} 处时间冲突的会议详情。` : `Show details of the ${arg} conflicting meeting overlap(s) in my schedule.`)
            : (zh ? '请列出日程中存在时间冲突的会议详情。' : 'Show details of the conflicting meetings in my schedule.')
        ];
      case 'tpl_schedule_find_free_slot':
        return [
          zh ? '查找空闲时间' : 'Find free slots',
          zh ? '帮我查找近期日程中可用的空闲时间段。' : 'Find available free time slots in my schedule.'
        ];
      case 'tpl_schedule_draft_reschedule':
        return [
          zh ? '起草改期通知' : 'Draft reschedule notice',
          zh ? '帮我为冲突会议起草改期通知，建议调整到：' : 'Draft a reschedule notice for the conflicting meeting, proposing to move it to: '
        ];
      case 'tpl_schedule_book_meeting':
        return [
          zh ? '预约新会议' : 'Schedule a meeting',
          zh ? '帮我预约一场新会议，主题为：' : 'Schedule a new meeting titled: '
        ];
      case 'tpl_schedule_view_week':
        return [
          zh ? '查看本周日程' : 'View week schedule',
          zh ? '列出我本周所有的日程安排。' : 'List all my scheduled meetings for this week.'
        ];
      case 'tpl_schedule_check_after_tomorrow':
        return [
          zh ? '查询近几天安排' : 'Check next few days',
          zh ? '帮我查询未来三天的会议日程安排。' : 'Check my scheduled meetings for the next three days.'
        ];
      case 'tpl_schedule_summarize_priorities':
        return [
          zh ? '梳理日程重点' : 'Summarize priorities',
          zh ? '帮我梳理接下来这些会议的重点与会前准备事项。' : 'Summarize the key priorities and preparation needed for my upcoming meetings.'
        ];
      case 'tpl_net_mitigate_loss':
        return [
          zh ? '如何降低丢包影响' : 'How to reduce packet loss',
          zh ? '根据当前网络遥测结果，我该如何降低丢包和视频卡顿影响？' : 'Based on the current telemetry, what concrete steps can I take to reduce packet loss and video stutter?'
        ];
      case 'tpl_net_check_av_settings':
        return [
          zh ? '检查音视频设置' : 'Check A/V settings',
          zh ? '查看我当前的音视频和编码器设置。' : 'Show my current audio/video and encoder settings.'
        ];
      case 'tpl_net_recheck_telemetry':
        return [
          zh ? '重新检测网络' : 'Recheck network',
          zh ? '重新检测当前会议的音视频遥测与网络质量。' : 'Recheck current audio/video telemetry and network quality.'
        ];
      case 'tpl_net_check_participants_media':
        return [CoreMediaStrings.followupListParticipantsLabel(), CoreMediaStrings.followupListParticipantsDetailedPrompt()];
      case 'tpl_net_explain_metrics':
        return [
          zh ? '解读网络指标' : 'Explain metrics',
          zh ? '请通俗解释当前 RTT、抖动和码率指标对通话体验的影响。' : 'Explain what the current RTT, jitter, and bitrate metrics mean for call quality.'
        ];
      case 'tpl_transcript_extract_actions':
        return [
          zh ? '提取待办事项' : 'Extract action items',
          zh ? '从刚才的会议语音转写中提取关键决定和待办事项。' : 'Extract the key decisions and action items from the spoken meeting transcripts.'
        ];
      case 'tpl_transcript_group_by_owner':
        return [
          zh ? '按负责人整理任务' : 'Group tasks by owner',
          zh ? '根据会议语音转写内容，按负责人整理各项任务。' : 'Organize the tasks discussed in the spoken transcripts by owner.'
        ];
      case 'tpl_transcript_open_questions':
        return [
          zh ? '列出尚未解决的问题' : 'List open questions',
          zh ? '列出会议语音转写中尚未形成明确结论的问题。' : 'List unresolved questions from the spoken meeting transcripts.'
        ];
      case 'tpl_chat_extract_actions':
        return [
          zh ? '提取聊天行动项' : 'Extract chat action items',
          zh ? '从会议聊天记录中提取关键决定和行动项待办。' : 'Extract key decisions and action items from the meeting chat messages.'
        ];
      case 'tpl_chat_unresolved_questions':
        return [
          zh ? '列出聊天未决问题' : 'List open chat topics',
          zh ? '列出会议聊天记录中尚未解答或待跟进的问题。' : 'List unanswered questions or open items from the meeting chat.'
        ];
      case 'tpl_tasks_prioritize':
        return [
          zh ? '按优先级排序' : 'Prioritize tasks',
          zh ? '将已提取的待办事项按优先级和影响程度排序。' : 'Sort the extracted action items by priority and impact.'
        ];
      case 'tpl_tasks_deadlines':
        return [
          zh ? '整理截止时间' : 'Organize deadlines',
          zh ? '为已提取的待办事项整理对应的负责人和截止时间。' : 'Organize the action items with owners and target deadlines.'
        ];
      case 'tpl_tasks_group_by_owner':
        return [
          zh ? '按负责人分类' : 'Group by owner',
          zh ? '将已提取的待办事项按负责人分类整理。' : 'Group the extracted action items by responsible person.'
        ];
      case 'tpl_tasks_draft_notice':
        return [
          zh ? '生成会后通知草稿' : 'Draft follow-up notice',
          zh ? '根据上述结论和待办生成一份简洁的会后通知草稿，发送对象为：' : 'Draft a concise post-meeting follow-up notice summarizing decisions and tasks for: '
        ];
      case 'tpl_prefs_explain_options':
        return [
          zh ? '解读偏好设置' : 'Explain preferences',
          zh ? '说明我当前的客户端及入会媒体偏好设置对参会体验的影响。' : 'Explain how my current client and join-media preferences affect meetings.'
        ];
      case 'tpl_prefs_adjust_join_media':
        return [
          zh ? '调整入会默认设置' : 'Adjust join defaults',
          zh ? '帮我调整入会媒体偏好设置为：' : 'Update my join-media preferences to: '
        ];
      case 'tpl_participants_diagnose_av':
        return [
          zh ? '诊断音视频质量' : 'Diagnose A/V quality',
          zh ? '检查当前音视频遥测与网络质量并给出建议。' : 'Check current audio/video telemetry and network quality.'
        ];
      case 'tpl_participants_summarize_chat':
        return [
          zh ? '总结聊天记录' : 'Summarize chat',
          zh ? '总结最近的会议聊天消息。' : 'Summarize the recent meeting chat messages.'
        ];
      default:
        return null;
    }
  }

  public static followupListParticipantsLabel(): string {
    return CoreMediaStrings.isZh() ? '查看参会者' : 'List Participants';
  }

  public static followupListParticipantsDetailedPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '列出当前参会者及音视频状态'
      : 'List current participants and their mic/camera states';
  }

  public static followupListParticipantsShortPrompt(): string {
    return CoreMediaStrings.isZh() ? '列出当前参会者状态' : 'List current participants';
  }

  public static followupJoinPrefsLabel(): string {
    return CoreMediaStrings.isZh() ? '入会媒体设置' : 'Join Media Prefs';
  }

  public static followupJoinPrefsPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '查看入会麦克风与摄像头偏好'
      : 'Check my join microphone and camera preferences';
  }

  public static followupClientSettingsLabel(): string {
    return CoreMediaStrings.isZh() ? '客户端设置' : 'Client Settings';
  }

  public static followupClientSettingsPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '查看当前客户端偏好设置'
      : 'Show my current client preferences';
  }

  public static followupCheckUpdatesLabel(): string {
    return CoreMediaStrings.isZh() ? '检查更新' : 'Check Updates';
  }

  public static followupCheckUpdatesPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '检查软件是否有新版本更新'
      : 'Check if a software update is available';
  }

  public static followupExtractActionsLabel(): string {
    return CoreMediaStrings.isZh() ? '提炼待办事项' : 'Extract Actions';
  }

  public static followupExtractActionsPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '根据当前内容列出所有待办事项和负责人'
      : 'List all action items and owners from the meeting';
  }

  public static followupDiagnoseLabel(): string {
    return CoreMediaStrings.isZh() ? '网络诊断' : 'Diagnose Network';
  }

  public static followupDiagnosePrompt(): string {
    return CoreMediaStrings.isZh()
      ? '检查当前会议网络质量诊断'
      : 'Diagnose current meeting network telemetry';
  }

  public static followupDiagnoseDevicesPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '检查当前会议网络质量与设备状态'
      : 'Inspect current meeting network quality and devices';
  }

  public static followupSummarizeChatLabel(): string {
    return CoreMediaStrings.isZh() ? '总结聊天' : 'Summarize Chat';
  }

  public static followupSummarizeChatPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '总结本场会议公屏聊天内容'
      : 'Summarize the public meeting chat';
  }

  public static followupSummarizeCaptionsLabel(): string {
    return CoreMediaStrings.isZh() ? '整理字幕' : 'Summarize Captions';
  }

  public static followupSummarizeCaptionsPrompt(): string {
    return CoreMediaStrings.isZh()
      ? '根据实时字幕总结关键讨论内容'
      : 'Summarize key discussion points from live captions';
  }

  public static followupScheduleLabel(): string {
    return CoreMediaStrings.isZh() ? '预约会议' : 'Schedule Meeting';
  }

  public static followupSchedulePrompt(): string {
    return CoreMediaStrings.isZh()
      ? '帮我查看近期预约会议'
      : 'Show my upcoming scheduled meetings';
  }

  public static minutesUnassignedOwner(): string {
    return CoreMediaStrings.isZh() ? '待分配' : 'Unassigned';
  }

  public static requestCancelled(): string {
    return CoreMediaStrings.isZh() ? '已取消生成。' : 'Request cancelled.';
  }

  public static rcReasonDeclined(): string {
    return CoreMediaStrings.isZh() ? '对方拒绝了远端控制' : 'Remote control request was declined';
  }

  public static rcReasonEnded(): string {
    return CoreMediaStrings.isZh() ? '远端控制已结束' : 'Remote control ended';
  }

  public static rcReasonTimedOut(): string {
    return CoreMediaStrings.isZh() ? '远端控制已超时' : 'Remote control timed out';
  }

  public static rcReasonHostUnsupported(): string {
    return CoreMediaStrings.isZh()
      ? '已拒绝控制请求，HarmonyOS 暂不支持被控注入'
      : 'Control request rejected: HarmonyOS does not support remote input injection';
  }

  public static rcReasonSingleWindowUnavailable(): string {
    return CoreMediaStrings.isZh()
      ? '对方仅共享单个窗口或当前不可被远程控制'
      : 'The other participant is sharing a single window or is unavailable for remote control';
  }

  public static rcReasonSourceOrPeerChanged(): string {
    return CoreMediaStrings.isZh()
      ? '共享源或参与者已变化，远端控制已结束'
      : 'Share source or participant changed; remote control ended';
  }

  public static rcReasonPeerStoppedInput(): string {
    return CoreMediaStrings.isZh() ? '对方停止了远端输入' : 'The peer stopped remote input';
  }

  public static rcReasonSignalingInterrupted(): string {
    return CoreMediaStrings.isZh() ? '远端控制信令通道中断' : 'Remote control signaling channel interrupted';
  }

  public static rcReasonProtocolError(): string {
    return CoreMediaStrings.isZh() ? '远端控制协议异常，已断开' : 'Remote control protocol error; disconnected';
  }

  public static rcReasonPeerBusy(): string {
    return CoreMediaStrings.isZh()
      ? '对方当前正忙于另一场远程控制'
      : 'The other participant is already in another remote control session';
  }

  public static rcReasonUnavailable(): string {
    return CoreMediaStrings.isZh() ? '当前无法发起远端控制' : 'Unable to start remote control right now';
  }

  public static rcShareSourceChanged(): string {
    return CoreMediaStrings.isZh()
      ? '共享源已变化，远端控制已结束'
      : 'Share source changed; remote control ended';
  }

  public static speechEnFallbackWhisper(whisperLabel: string): string {
    return CoreMediaStrings.isZh()
      ? `系统 CoreSpeechKit 暂不支持英文离线识别，已切换云端 ASR (${whisperLabel})`
      : `CoreSpeechKit does not support English ('en'); switched to cloud ASR (${whisperLabel}).`;
  }

  public static speechEnCloudDisabled(): string {
    return CoreMediaStrings.isZh()
      ? '系统 CoreSpeechKit 仅支持中文，且当前会议限制或禁用了云端语音转写'
      : "CoreSpeechKit does not support English ('en'), and cloud ASR is disabled in this session.";
  }

  public static speechEnNotConfigured(): string {
    return CoreMediaStrings.isZh()
      ? '系统 CoreSpeechKit 仅支持中文，且未配置可用的云端或离线英文 ASR 服务'
      : "CoreSpeechKit does not support English ('en'), and no cloud or offline English ASR endpoint is configured.";
  }

  public static voiceSystemZhOnly(): string {
    return CoreMediaStrings.isZh()
      ? '系统端侧离线语音仅支持中文，请在英语场景配置云端识别服务'
      : 'System offline speech only supports Chinese; configure cloud ASR for English.';
  }

  public static voiceSystemFailed(errorCode: number): string {
    return CoreMediaStrings.isZh()
      ? `系统语音识别失败 (${errorCode})`
      : `System speech recognition failed (${errorCode}).`;
  }

  public static voiceMicStartFailed(): string {
    return CoreMediaStrings.isZh()
      ? '无法启动麦克风录音，请重试'
      : 'Failed to start microphone capture.';
  }

  public static voiceTranscriptionFailed(safeError: string): string {
    return CoreMediaStrings.isZh()
      ? `语音识别失败：${safeError}`
      : `Speech transcription failed: ${safeError}`;
  }

  public static voiceTooShort(): string {
    return CoreMediaStrings.isZh()
      ? '说话时间太短，请重试'
      : 'Recording too short; please try again.';
  }

  public static voiceNoSpeech(): string {
    return CoreMediaStrings.isZh()
      ? '未识别到有效语音内容'
      : 'No intelligible speech was recognized.';
  }

  public static speechRequestFailed(): string {
    return CoreMediaStrings.isZh() ? '语音服务请求失败' : 'Speech request failed.';
  }

  public static speechModelRequiresWsEndpoint(model: string): string {
    return CoreMediaStrings.isZh()
      ? `模型 ${model} 需要对应的 WebSocket 实时流式端点，当前配置无法自动匹配`
      : `Model ${model} requires a compatible WebSocket realtime streaming endpoint.`;
  }

  public static speechModelRequiresRealtimeEndpoint(model: string): string {
    return CoreMediaStrings.isZh()
      ? `模型 ${model} 仅支持实时流式协议，请检查端点地址`
      : `Model ${model} requires a realtime streaming endpoint.`;
  }

  public static speechWsClosedBeforeReady(code: number): string {
    return CoreMediaStrings.isZh()
      ? `语音连接在就绪前已关闭 (${code})`
      : `WebSocket closed before speech session became ready (${code}).`;
  }

  public static speechWsClosedUnexpectedly(code: number): string {
    return CoreMediaStrings.isZh()
      ? `语音连接意外断开 (${code})`
      : `WebSocket closed unexpectedly (${code}).`;
  }

  public static speechWsTimedOutBeforeReady(): string {
    return CoreMediaStrings.isZh()
      ? '语音连接在会话就绪前已超时或关闭'
      : 'WebSocket connection closed or timed out before speech session became ready.';
  }

  public static speechWsTimedOut(): string {
    return CoreMediaStrings.isZh() ? 'WebSocket 语音连接超时' : 'WebSocket connection timed out.';
  }

  public static speechNotWsProtocol(): string {
    return CoreMediaStrings.isZh()
      ? '当前模型不属于 WebSocket 流式协议'
      : 'Selected endpoint/model does not use WebSocket streaming.';
  }

  public static speechProbeCancelled(): string {
    return CoreMediaStrings.isZh() ? '请求已取消' : 'Request cancelled.';
  }

  public static speechProbeClosedBeforeReady(): string {
    return CoreMediaStrings.isZh()
      ? '语音连接在会话就绪前已关闭'
      : 'WebSocket closed before speech session became ready.';
  }

  public static speechProbeWsOkWithText(model: string, preview: string, latencyMs: number): string {
    return CoreMediaStrings.isZh()
      ? `流式语音测试通过 (${model} · "${preview}" · ${latencyMs}ms)`
      : `Streaming speech probe succeeded (${model} · "${preview}" · ${latencyMs}ms).`;
  }

  public static speechProbeWsOk(model: string, latencyMs: number): string {
    return CoreMediaStrings.isZh()
      ? `流式语音连接成功 (${model} · ${latencyMs}ms)`
      : `Streaming speech probe succeeded (${model} · ${latencyMs}ms).`;
  }

  public static speechProbeWsTimedOut(): string {
    return CoreMediaStrings.isZh() ? 'WebSocket 语音测试超时' : 'WebSocket connection timed out.';
  }

  public static speechHttpCustomNotFound(httpStatus: number): string {
    return CoreMediaStrings.isZh()
      ? `未找到自定义语音接口 (HTTP ${httpStatus})，请检查接口地址与路径`
      : `Speech endpoint not found (HTTP ${httpStatus}); check your custom path.`;
  }

  public static speechHttpUnsupported(httpStatus: number): string {
    return CoreMediaStrings.isZh()
      ? `当前服务端点不支持该语音转写协议 (HTTP ${httpStatus})`
      : `This endpoint does not support the speech transcription protocol (HTTP ${httpStatus}).`;
  }

  public static speechHttpAuthFailed(httpStatus: number): string {
    return CoreMediaStrings.isZh()
      ? `语音服务鉴权失败 (HTTP ${httpStatus})，请检查 API Key 或自定义请求头`
      : `Speech authentication failed (HTTP ${httpStatus}); check API key or custom headers.`;
  }

  public static speechHttpBadRequest(sanitized: string): string {
    return CoreMediaStrings.isZh()
      ? `语音转写请求无效：${sanitized}`
      : `Invalid speech transcription request: ${sanitized}`;
  }

  public static speechHttpFailed(sanitized: string): string {
    return CoreMediaStrings.isZh()
      ? `语音转写失败：${sanitized}`
      : `Speech transcription failed: ${sanitized}`;
  }

  public static speechAudioEmpty(): string {
    return CoreMediaStrings.isZh() ? '音频数据不能为空' : 'Audio payload cannot be empty.';
  }

  public static speechWavSizeInvalid(): string {
    return CoreMediaStrings.isZh() ? '音频负载大小超出允许范围' : 'Invalid WAV audio payload size.';
  }

  public static speechWsRequiresWsTransport(): string {
    return CoreMediaStrings.isZh()
      ? '实时流式模型需要通过 WebSocket 会话传输'
      : 'Streaming WebSocket model requires WebSocket transport.';
  }

  public static speechProbeHttpOkWithText(model: string, preview: string, latencyMs: number): string {
    return CoreMediaStrings.isZh()
      ? `语音服务连通性测试通过 (${model} · "${preview}" · ${latencyMs}ms)`
      : `Speech endpoint verified (${model} · "${preview}" · ${latencyMs}ms).`;
  }

  public static speechProbeHttpOk(model: string, latencyMs: number): string {
    return CoreMediaStrings.isZh()
      ? `语音服务连通性测试通过 (${model} · ${latencyMs}ms)`
      : `Speech endpoint verified (${model} · ${latencyMs}ms).`;
  }

  public static speechInvalidEndpointUrl(): string {
    return CoreMediaStrings.isZh() ? '无效的语音服务端点地址' : 'Invalid speech endpoint URL.';
  }
}
