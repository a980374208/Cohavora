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
      ? '我想修改上述参数细节：'
      : 'I want to modify those details: ';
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
