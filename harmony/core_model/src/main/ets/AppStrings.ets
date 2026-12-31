// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppLanguage, AppLocale } from './AppLanguage';

export const APP_LANGUAGE_STORAGE_KEY: string = 'cohavora_app_language';

const ZH_STRINGS: Map<string, string> = new Map<string, string>();
const EN_STRINGS: Map<string, string> = new Map<string, string>();

function reg(key: string, zh: string, en: string): void {
  ZH_STRINGS.set(key, zh);
  EN_STRINGS.set(key, en);
}

// UI grounding labels
reg('grounding_home_today_upcoming', '今日与近期日程', 'Upcoming Schedule');
reg('grounding_home_recent_history', '最近会议与纪要', 'Recent History & Minutes');
reg('grounding_contacts_directory_results', '全员目录搜索结果', 'Directory Search Results');
reg('grounding_harmony_encoder_auto', '自动优选', 'Auto');
reg('grounding_harmony_encoder_software', '仅软件编码', 'Software');
reg('grounding_harmony_encoder_ohos_avcodec', '仅硬件编码', 'Hardware Only');
reg('grounding_about_evidence', '最近异常与诊断留证', 'Recent Diagnostic Evidence');
reg('grounding_audio_route_tile', '播放：<route>', 'Audio: <route>');
reg('grounding_audio_route_bluetooth', '蓝牙音频', 'Bluetooth');
reg('grounding_share_quality_smooth', '流畅优先 (1080p 30fps)', 'Smooth (1080p 30fps)');

// App & Tabs
reg('app_name', 'Cohavora', 'Cohavora');
reg('nav_home', '会议', 'Meetings');
reg('nav_meetings', '会中', 'In Meeting');
reg('nav_contacts', '通讯录', 'Contacts');
reg('nav_settings', '设置', 'Settings');

reg('meeting_shared_key', '本次会议的共享密钥', 'Shared key for this meeting');
reg('error_encrypted_join', '加密会议需要可用的加密后端和本次会议的共享密钥。', 'An encryption backend and a shared key for this meeting are required.');
reg('invite_key_confirmation_failed', '端到端加密会议密钥确认失败，无法接受邀请。', 'Encrypted meeting key confirmation failed.');
reg('error_media_join', '会议媒体初始化失败。', 'Meeting media initialization failed.');
reg('error_share_capture', '屏幕共享未启动或已被系统停止。', 'Screen capture did not start or was stopped by the system.');
reg('meeting_credentials_incomplete', '会议 ID 或入会凭据缺失', 'Missing meeting ID or join credentials');
reg('call_unsupported', '不支持的通话类型', 'Unsupported call type');
reg('error_share_emulator_unsupported', '当前鸿蒙模拟器缺少系统录屏授权服务（screenrecorder），无法启动屏幕共享，请使用鸿蒙真机测试。', 'HarmonyOS Emulator does not include the system screen-capture consent service (screenrecorder). Please test screen sharing on a real HarmonyOS device.');
reg('error_share_consent_canceled', '已取消屏幕共享授权。', 'Screen sharing authorization was canceled.');
reg('error_share_consent_timeout', '等待系统录屏授权超时，请确认设备支持屏幕录制并重试。', 'Timed out waiting for system screen-capture consent. Ensure this device supports screen capture and retry.');
reg('error_share_requires_meeting', '请先加入或发起会议后再开始屏幕共享。', 'Join or start a meeting before starting screen sharing.');
reg('share_starting_prompt', '正在请求系统屏幕共享授权...', 'Requesting system screen-capture consent...');
reg('share_paused_frame_title', '屏幕共享已暂停', 'Screen sharing is paused');
reg('share_paused_frame_subtitle', '主讲人恢复后将继续显示画面', 'Sharing will resume shortly');
reg('share_content_hidden_banner', '共享窗口已隐藏，远端暂时不可见', 'Shared window is hidden; remote participants cannot see it');
reg('share_host_permission_denied', '当前仅允许主持人共享屏幕', 'Only the meeting host can share screens right now');
reg('copilot_e2ee_blocked_notice', '当前为端到端加密会议，AI 副驾已默认阻止访问会中上下文与工具。如需使用，请先手动临时授权。', 'This is an E2EE meeting. AI Copilot access to meeting context and tools is blocked by default until you explicitly authorize this session.');
reg('copilot_e2ee_authorize_btn', '本场会议临时授权 AI 访问上下文', 'Authorize AI context for this meeting');
reg('copilot_e2ee_revoke_btn', '已授权本场会议上下文（点击撤销）', 'Session context authorized (tap to revoke)');
reg('copilot_ask_mode_badge', '仅问答（只读）', 'Ask Mode (Read-only)');
reg('copilot_agent_mode_badge', '智能体（可执行）', 'Agent Mode');

// Common Actions & Status
reg('action_confirm', '确定', 'Confirm');
reg('action_cancel', '取消', 'Cancel');
reg('action_retry', '重试', 'Retry');
reg('action_save', '保存', 'Save');
reg('action_close', '关闭', 'Close');
reg('action_copy', '复制', 'Copy');
reg('action_done', '完成', 'Done');
reg('status_online', '在线', 'Online');
reg('status_offline', '离线', 'Offline');
reg('status_in_meeting', '会议中', 'In Meeting');
reg('status_busy', '忙碌', 'Busy');
reg('status_connecting', '连接中...', 'Connecting...');
reg('status_reconnecting', '正在重新连接...', 'Reconnecting...');
reg('status_connected', '已连接', 'Connected');
reg('status_disconnected', '已断开', 'Disconnected');

// Service Endpoint & Network Errors
reg('error_network_unavailable', '网络不可用，请检查网络连接', 'Network unavailable. Please check your connection.');
reg('error_request_timeout', '请求超时，请稍后重试', 'Request timed out. Please try again later.');
reg('error_server_unreachable', '无法连接到服务器，请检查服务地址', 'Unable to reach server. Check your server URL.');
reg('error_cleartext_disallowed', '当前策略不允许使用明文 HTTP 连接', 'Cleartext HTTP connections are blocked by security policy.');
reg('error_invalid_server_url', '服务器地址格式无效', 'Invalid server URL format.');
reg('error_redirect_blocked', '已拦截跨主机重定向请求', 'Cross-host redirect was blocked for security.');
reg('error_unauthorized', '登录状态已过期，请重新登录', 'Session expired. Please sign in again.');
reg('error_forbidden', '没有权限执行该操作', 'Permission denied for this operation.');
reg('error_not_found', '请求的资源不存在', 'Requested resource was not found.');
reg('error_server_internal', '服务器内部异常，请稍后重试', 'Internal server error. Please try again later.');
reg('error_captcha_required', '需要图形验证码', 'Captcha verification required.');
reg('error_captcha_invalid', '验证码错误或已过期', 'Invalid or expired captcha.');
reg('error_invalid_credentials', '账号或密码错误', 'Invalid account or password.');
reg('error_account_locked', '账号已被锁定或受限', 'Account is locked or restricted.');
reg('error_meeting_not_found', '会议不存在或已结束', 'Meeting does not exist or has ended.');
reg('error_meeting_full', '会议人数已达上限', 'Meeting has reached participant capacity.');
reg('error_unknown_with_code', '操作失败（错误码 {0}）：{1}', 'Operation failed (code {0}): {1}');

// Meeting Disconnect Notices
reg('disconnect_user_left', '已退出会议', 'You left the meeting.');
reg('disconnect_host_ended', '主持人已结束本场会议', 'The host has ended the meeting.');
reg('disconnect_removed_by_host', '您已被主持人移出会议', 'You were removed from the meeting by the host.');
reg('disconnect_duplicate_identity', '账号已在其他设备加入该会议', 'Your account joined this meeting from another device.');
reg('disconnect_network_lost', '网络连接中断，无法恢复通话', 'Network connection lost and could not recover.');
reg('disconnect_auth_revoked', '会议令牌失效或被吊销', 'Meeting token expired or revoked.');
reg('disconnect_room_closed', '会议室已关闭', 'Meeting room closed.');
reg('disconnect_generic', '通话已断开：{0}', 'Call disconnected: {0}');

// Media & Hardware Diagnostics
reg('media_mic_permission_required', '需要麦克风权限才能开启语音', 'Microphone permission is required for audio.');
reg('media_camera_permission_required', '需要摄像头权限才能开启视频', 'Camera permission is required for video.');
reg('media_mod_host_muted_mic', '主持人已将你静音', 'The host muted your microphone.');
reg('media_mod_host_requested_mic', '主持人邀请你开启麦克风', 'The host asks you to turn on your microphone.');
reg('media_mod_host_disabled_cam', '主持人已关闭你的摄像头', 'The host turned off your camera.');
reg('media_mod_host_requested_cam', '主持人邀请你开启摄像头', 'The host asks you to turn on your camera.');
reg('media_mic_publish_failed', '麦克风音频发布失败，已关闭麦克风，请重试', 'Failed to publish microphone audio. Microphone has been turned off; please retry.');
reg('media_camera_publish_failed', '摄像头视频发布失败，已关闭摄像头，请重试', 'Failed to publish camera video. Camera has been turned off; please retry.');
reg('media_screen_share_permission_required', '需要录屏授权才能共享屏幕', 'Screen capture consent is required to share screen.');
reg('media_share_already_active', '当前已有参会者在共享屏幕', 'Another participant is currently sharing their screen.');
reg('media_route_system_default', '跟随系统', 'Follow System');
reg('media_route_speaker', '扬声器', 'Speaker');
reg('media_route_earpiece', '听筒', 'Earpiece');
reg('media_route_bluetooth', '蓝牙音频', 'Bluetooth');
reg('media_route_wired', '有线耳机', 'Wired Headset');
reg('media_route_nearlink', '星闪音频', 'NearLink');
reg('media_route_usb', 'USB 音频', 'USB Audio');
reg('media_device_check_ok', '设备检测通过，麦克风、摄像头与网络就绪', 'Device check passed: mic, camera, and network ready.');
reg('media_device_check_warn', '部分外设未就绪，请检查授权与网络', 'Some devices or permissions are unavailable.');
reg('media_codec_pref_switched_banner', '视频编码配置已更新（{0}），重开摄像头或共享后生效', 'Video codec preference updated ({0}); applies to new video tracks.');

// Speech & AI Assistant & Minutes
reg('speech_listening', '正在实时识别...', 'Listening...');
reg('speech_idle', '语音识别未启动', 'Speech recognition idle');
reg('speech_fallback_whisper', '使用云端 Whisper 流式识别', 'Using cloud Whisper streaming ASR');
reg('speech_core_kit', '使用系统离线语音识别引擎', 'Using system CoreSpeechKit ASR');
reg('speech_offline_vosk', '使用端侧 8 路并发离线语音识别', 'Using on-device 8-way offline ASR');
reg('speech_agent_connecting', '正在请求共享字幕代理...', 'Requesting shared caption agent...');
reg('speech_agent_active', '共享字幕代理已开启', 'Shared caption agent active');
reg('speech_agent_conflict', '房间内已有字幕代理在运行', 'Another caption agent is active in this room');
reg('speech_agent_failed', '字幕代理启动失败', 'Caption agent failed to start');
reg('minutes_section_summary', '会议摘要', 'Summary');
reg('minutes_section_keypoints', '核心要点', 'Key Points');
reg('minutes_section_decisions', '关键结论', 'Key Decisions');
reg('minutes_section_actions', '待办事项', 'Action Items');
reg('minutes_auto_saved', '已自动保存本次会议纪要', 'Meeting minutes auto-saved.');
reg('minutes_no_transcripts', '暂无可用转写记录，无法生成纪要', 'No transcripts available to generate meeting minutes.');
reg('assistant_not_configured', '尚未配置 AI 会议助手接口地址与密钥', 'AI Meeting Assistant endpoint and API key are not configured.');

// Copilot Multimodal Images, Voice Input, Streaming ASR, Minutes & Tools Parity
reg('copilot_add_image_btn', '添加图片', 'Add Image');
reg('copilot_image_limit_toast', '每条消息最多添加 4 张图片', 'You can attach at most 4 images per message.');
reg('copilot_image_too_large_toast', '图片超过 10MB 限制或无法解码，已跳过', 'Skipped image over 10MB or failed to decode.');
reg('copilot_image_process_failed', '图片处理失败，请重试其他图片', 'Failed to process image attachment.');
reg('copilot_image_history_omitted', '历史图片未保留原图数据', 'Historical image preview unavailable');
reg('copilot_image_session_title', '图片对话：{0}', 'Image query: {0}');
reg('copilot_voice_mic_tooltip', '语音输入', 'Voice Input');
reg('copilot_voice_stop_tooltip', '完成语音输入', 'Finish Voice Input');
reg('copilot_voice_transcribing', '正在转写...', 'Transcribing...');
reg('copilot_voice_listening', '正在聆听...', 'Listening...');
reg('copilot_voice_finish', '完成', 'Done');
reg('copilot_voice_settings_btn', '语音设置', 'Voice Settings');
reg('copilot_voice_permission_denied', '需要麦克风权限才能使用语音输入', 'Microphone permission is required for voice input.');
reg('copilot_voice_e2ee_cloud_blocked', '端到端加密会议中已禁用云端语音转写', 'Cloud voice transcription is disabled in E2EE meetings.');
reg('copilot_voice_mic_busy_in_meeting', '会议中麦克风正在占用，请切换自动或云端识别模式', 'Microphone is busy in meeting. Switch to Auto or Cloud recognition mode.');
reg('copilot_voice_no_speech_detected', '未检测到有效人声，请重试', 'No speech detected. Please try again.');
reg('copilot_voice_not_configured', '尚未配置可用的语音识别服务地址或模型', 'Speech recognition endpoint or model is not configured.');
reg('copilot_voice_system_unavailable', '当前设备不支持系统离线语音识别', 'System offline speech recognition is unavailable on this device.');
reg('copilot_voice_backend_system', '端侧离线识别', 'System Offline ASR');
reg('copilot_voice_backend_cloud_ws', '云端实时流式识别', 'Cloud Streaming ASR');
reg('copilot_voice_backend_cloud_http', '云端分段转写', 'Cloud HTTP ASR');
reg('copilot_voice_backend_meeting_tap', '会中旁路语音流', 'Meeting Audio Tap');
reg('speech_model_tts_unsupported', '该模型为语音合成 (TTS) 模型，不支持语音转文字识别。', 'This model is a Text-to-Speech (TTS) model and does not support speech recognition.');
reg('speech_model_async_filetrans_unsupported', '该模型为异步文件转写模型，不支持实时麦风与流式听写。', 'This model is an async file-transcription model and does not support real-time dictation.');
reg('copilot_profile_summary_edit', '修改', 'Edit');
reg('copilot_history_new_btn', '新建对话', 'New Chat');
reg('copilot_history_export_btn', '导出', 'Export');
reg('copilot_slash_summary_desc', '整理当前会议要点、决议与待办（挂载聊天与转写上下文）', 'Summarize key points, decisions, and actions with chat + transcript context');
reg('copilot_slash_summary_prompt', '请根据本场会议的转写记录与聊天内容，梳理核心讨论要点、最终结论以及带负责人的待办清单。', 'Please summarize the key topics, decisions, and owner-assigned action items from the transcript and chat.');
reg('copilot_slash_transcript_desc', '梳理并检索近期发言转写（挂载转写上下文）', 'Review or query recent transcripts with transcript context');
reg('copilot_slash_transcript_prompt', '请结合近期发言转写，帮我回顾刚才的关键讨论内容。', 'Please review the key discussion points from recent meeting transcripts.');
reg('copilot_slash_diagnose_desc', '分析当前音视频与网络 QoS 指标（挂载遥测上下文）', 'Analyze media QoS and network telemetry with telemetry context');
reg('copilot_slash_diagnose_prompt', '请结合当前通话遥测指标，诊断音视频卡顿、丢包或码率波动原因并给出建议。', 'Please diagnose any audio/video quality, packet loss, or bitrate issues from current telemetry.');
reg('copilot_slash_schedule_desc', '查询或规划近期日程与会议（挂载日程上下文）', 'Query or plan meetings with schedule context');
reg('copilot_slash_schedule_prompt', '请帮我查看接下来的会议安排，或按我的要求预约一场新会议。', 'Please check my upcoming meetings or help schedule a new meeting.');
reg('copilot_slash_prefs_desc', '检查或修改客户端音视频、字幕与共享偏好', 'Inspect or update audio, video, caption, and share preferences');
reg('copilot_slash_prefs_prompt', '请帮我检查当前的入会音视频默认开关、字幕与屏幕共享设置。', 'Please inspect my default join audio/video, caption, and screen share preferences.');
reg('copilot_slash_ask_desc', '切换到只读 Ask 问答模式', 'Switch to read-only Ask mode');
reg('copilot_slash_agent_desc', '切换到可执行 Agent 操作模式', 'Switch to tool-enabled Agent mode');
reg('copilot_slash_clear_desc', '清空当前对话消息', 'Clear current conversation messages');
reg('minutes_cancel_btn', '取消生成', 'Cancel');
reg('minutes_source_ai', 'AI 生成', 'AI Generated');
reg('minutes_source_local_auto', '本地自动', 'Local Auto');
reg('minutes_source_manual', '手动整理', 'Manual');
reg('minutes_cloud_failed_notice', '云端纪要生成失败，已保留或回退本地提取：{0}', 'Cloud minutes failed; kept or fell back to local extraction: {0}');
reg('minutes_export_meeting_code', '会议号', 'Meeting ID');
reg('minutes_export_time', '导出时间', 'Exported At');
reg('minutes_export_source', '生成方式', 'Source');
reg('minutes_export_appendix_transcripts', '附录一：会议语音转写记录', 'Appendix A: Meeting Transcripts');
reg('minutes_export_appendix_chat', '附录二：近期会中聊天记录（最多 30 条）', 'Appendix B: Recent Meeting Chat (Up to 30 Messages)');
reg('speech_translation_degraded', '云端翻译连续失败或鉴权异常，实时翻译已自动暂停，仅保留原文。', 'Cloud translation degraded due to repeated errors or auth failure; paused translation and kept original captions.');
reg('room_agent_confirm_title', '启动共享字幕代理确认', 'Start Shared Caption Agent');
reg('room_agent_confirm_mode_prefer', '推荐：由共享房间代理统一协调字幕与翻译，避免多人重复转写冲突。', 'Recommended: shared room agent coordinates captions and translation without duplicate work.');
reg('room_agent_confirm_mode_local', '当前偏好为仅本地翻译：建议保持原文或按需为本场临时开启翻译。', 'Current preference is local-only translation: you can keep original captions or override for this room.');
reg('room_agent_confirm_translate_toggle', '同步启用会中实时翻译', 'Enable live translation in room agent');
reg('room_agent_confirm_target_lang', '目标翻译语言', 'Target translation language');
reg('room_agent_confirm_override_toggle', '本场临时覆盖翻译接口与模型', 'Override translation endpoint & model for this room');
reg('room_agent_confirm_start_btn', '确认启动字幕代理', 'Confirm Start Agent');
reg('ai_profile_copy_suffix', ' 副本', ' Copy');
reg('tool_preview_moderate_camera_off', '关闭参会者 {0} 的摄像头', 'Turn off camera for {0}');
reg('tool_preview_moderate_camera_on', '邀请参会者 {0} 开启摄像头', 'Ask {0} to turn on camera');
reg('tool_preview_moderate_whiteboard', '调整参会者 {0} 的白板权限为：{1}', 'Set whiteboard permission for {0} to: {1}');
reg('tool_preview_moderate_mute_all', '全体参会者静音（允许自行解除：{0}）', 'Mute all participants (allow self-unmute: {0})');
reg('tool_preview_moderate_kick', '将参会者 {0} 移出当前会议{1}', 'Remove {0} from current meeting{1}');
reg('tool_preview_contact_block', '将联系人 {0} 加入黑名单：{1}', 'Update block status for {0}: {1}');
reg('tool_preview_pref_diff_item', '{0}：{1} -> {2}', '{0}: {1} -> {2}');
reg('tool_err_cannot_moderate_self', '不能对自己执行主持人管控操作。', 'Cannot perform host moderation on yourself.');
reg('tool_err_cannot_moderate_agent', '不能对系统字幕机器人执行参会者管控操作。', 'Cannot moderate system caption agent participant.');
reg('tool_err_participant_not_in_room', '未在当前会议中找到目标参会者，请先刷新参会者列表。', 'Participant not found in current meeting; please refresh participant list.');
reg('tool_err_update_blocked_in_meeting', '会议进行中不允许安装更新重启应用，请先结束通话后再试。', 'Cannot install updates while in a meeting. End the call and try again.');
reg('tool_err_call_blocked_contact', '该联系人已被拉黑，无法发起呼叫或邀请。', 'Cannot call or invite a blocked contact.');
reg('ai_settings_voice_mode_title', 'Copilot 语音输入模式', 'Copilot Voice Input Mode');
reg('ai_settings_voice_mode_auto', '自动（优先云端流式/分段）', 'Auto (Cloud Streaming First)');
reg('ai_settings_voice_mode_system', '仅端侧系统离线识别', 'System Offline Only');
reg('ai_settings_voice_mode_cloud', '仅云端模型识别', 'Cloud ASR Only');
reg('ai_settings_sys_speech_ready', '端侧中文离线识别可用', 'System Offline ASR Ready');
reg('ai_settings_sys_speech_unavailable', '端侧离线识别不可用', 'System Offline ASR Unavailable');
reg('ai_settings_prefer_room_agent', '优先使用共享房间字幕代理', 'Prefer Shared Room Caption Agent');
reg('ai_settings_prefer_room_agent_desc', '房间代理在线时，会中字幕与翻译优先由代理协调，减少重复消耗与竞争。', 'When a room agent is active, coordinate captions and translation through it first.');
reg('ai_settings_models_url_preview', '模型列表接口预览：{0}', 'Models list URL preview: {0}');
reg('ai_settings_timeout_connect_s', '连接超时（秒，1~120）', 'Connect timeout (s, 1-120)');
reg('ai_settings_timeout_idle_s', '空闲读取超时（秒，5~600）', 'Idle timeout (s, 5-600)');
reg('ai_settings_key_invalid_chars', '密钥包含空格或换行等非法控制字符，请检查后重试。', 'API key contains whitespace or control characters. Please check and retry.');
reg('ai_settings_reset_defaults', '恢复默认', 'Reset Defaults');
reg('ai_settings_info_dialog_close', '知道了', 'Got It');
reg('ai_info_protocol_title', '对话协议、模型能力与安全边界', 'Protocol, Capabilities & Privacy Boundary');
reg('ai_info_protocol_body', '1. 支持 OpenAI Chat/Responses、Anthropic Messages 与 Gemini SSE 流式协议。\n2. 密钥按服务端与账号维度隔离存储在硬件加密库或仅驻留内存。\n3. 端到端加密会议默认禁止 AI 访问会中上下文，需在本场会议手动临时授权。', '1. Supports OpenAI Chat/Responses, Anthropic Messages, and Gemini SSE streaming.\n2. Secrets are isolated per server and account in hardware encrypted storage or memory only.\n3. E2EE meetings block AI context and tool access until explicitly authorized.');
reg('ai_info_speech_title', '语音转写协议与多模式说明', 'Speech Transcription & Voice Input');
reg('ai_info_speech_body', '1. 支持 OpenAI /audio/transcriptions、Chat InputAudio 以及阿里云百炼 Qwen/Paraformer WebSocket 实时流式识别。\n2. 复用对话配置模式下仍可单独覆盖语音识别模型。\n3. 会中开启端到端加密时自动阻断云端语音上传。', '1. Supports OpenAI multipart, Chat InputAudio, and DashScope WebSocket realtime ASR.\n2. Follow-Chat mode still allows choosing a separate speech model.\n3. Cloud voice upload is blocked automatically when meeting E2EE is enabled.');
reg('ai_info_tools_title', 'AI 智能体工具授权说明', 'Agent Tool Permissions');
reg('ai_info_tools_body', '查询日程、与会人员与媒体设备等只读工具可由 Agent 自动调用；新建日程、主持人踢人/全员静音、变更客户端配置与通讯录写操作必须经过您的明确点击确认才会执行。', 'Read-only queries run automatically; write actions such as scheduling, host moderation, settings changes, and contact updates require explicit confirmation.');
reg('ai_info_voice_title', '语音听写与会中音频旁路', 'Voice Dictation & Meeting Audio Tap');
reg('ai_info_voice_body', '非会中使用独立麦克风采音；会中开启麦克风时，自动模式或云端模式会直接旁路复用现有会议音频流，避免抢占麦克风设备。', 'Uses a dedicated recorder outside meetings; inside an active mic meeting, Auto/Cloud mode taps the existing mic stream without hardware contention.');
reg('ai_info_captions_title', '会中实时字幕与翻译架构', 'Live Captions & Room Translation');
reg('ai_info_captions_body', '支持双语并列、仅看译文与仅看原文三种展示；当网络或鉴权连续失败时，会触发安全降级并保留原始语音字幕。', 'Supports Bilingual, Translated-only, and Original-only views. Repeated network or auth failures degrade gracefully while preserving original captions.');

// Remote Control & Whiteboard & Recording
reg('remote_control_requested', '正在请求远程控制权限...', 'Requesting remote control...');
reg('remote_control_granted', '已获远程控制授权', 'Remote control granted');
reg('remote_control_revoked', '远程控制已结束', 'Remote control ended');
reg('recording_started', '本地会议录制已开始', 'Local meeting recording started');
reg('recording_stopped', '本地会议录制已保存', 'Local meeting recording saved');
reg('recording_failed', '本地录制失败：{0}', 'Local recording failed: {0}');
reg('chat_attachment_too_large', '附件超出允许的大小限制', 'Attachment exceeds maximum allowed size.');
reg('chat_attachment_invalid_type', '不支持该附件文件类型', 'Unsupported attachment file type.');

// Storage & Credentials
reg('storage_ai_history_save_failed', '助手历史未保存，当前修改可能在退出后丢失。', 'Assistant history was not saved. Changes may be lost on exit.');
reg('storage_credential_save_failed', '保存登录凭证失败', 'Failed to persist credentials securely.');
reg('storage_session_invalid', '本地会话已失效，需要重新登录', 'Saved session is invalid; sign-in required.');

// Updates
reg('update_available_title', '发现新版本 {0}', 'Update available: {0}');
reg('update_up_to_date', '当前已是最新版本', 'You are on the latest version.');
reg('update_signature_failed', '更新清单签名校验失败，已阻止安装', 'Update manifest signature verification failed.');
reg('err_account_disabled', '该账号已被禁用，请联系管理员', 'This account has been disabled. Please contact your administrator.');
reg('err_password_changed', '密码已被修改，请使用新密码重新登录', 'Password was changed. Please sign in again with your new password.');
reg('err_session_revoked', '当前会话已失效或被踢出，请重新登录', 'This session was revoked or signed out. Please sign in again.');
reg('err_refresh_token_expired', '登录态已过期，请重新登录', 'Your long-lived session expired. Please sign in again.');
reg('session_kicked_duplicated', '账号已在同端其他设备登录（{0}），当前会话已下线', 'Your account signed in on another device ({0}); this session was signed out.');
reg('session_kicked_password_changed', '登录密码已修改，全端会话已下线，请重新登录', 'Password updated. All sessions have been signed out; please sign in again.');
reg('session_kicked_account_disabled', '账号已被禁用，当前会话已强制下线', 'Account disabled; this session has been signed out.');
reg('session_kicked_revoked', '当前会话已被移除或吊销，请重新登录', 'Current session has been revoked; please sign in again.');
reg('session_refresh_expired', '长期凭证已过期，请重新登录', 'Long-lived session expired; please sign in again.');

// Copilot Chat Panel & Meeting Agent Frozen Keys
reg('copilot_default_title_meeting', '会中 AI 助手', 'In-Meeting AI Copilot');
reg('copilot_default_title_lobby', '大厅 AI 助手', 'Lobby AI Copilot');
reg('copilot_status_paused', '会中暂停', 'Paused');
reg('copilot_status_configured', '已配置', 'Configured');
reg('copilot_status_unconfigured', '未配置', 'Not Configured');
reg('copilot_mode_agent', 'Agent 操作', 'Agent');
reg('copilot_mode_ask', 'Ask 问答', 'Ask');
reg('copilot_history_btn', '历史', 'History');
reg('copilot_new_chat_btn', '新建', 'New');
reg('copilot_settings_btn', '设置', 'Settings');
reg('copilot_close_btn', '关闭', 'Close');
reg('copilot_export_btn', '导出', 'Export');
reg('copilot_clear_btn', '清空', 'Clear');
reg('copilot_not_configured_title', '尚未配置 AI 模型端点', 'AI model endpoint not configured');
reg('copilot_not_configured_desc', '请前往设置填写大模型接口地址、模型名称与 API 密钥，配置后即可开启智能对话。', 'Open AI Settings to configure your API endpoint, model, and key.');
reg('copilot_go_settings_btn', '前往设置配置 AI 模型 ›', 'Configure in Settings ›');
reg('copilot_e2ee_title', '本场会议已开启端到端加密 (E2EE)', 'End-to-End Encryption Active');
reg('copilot_e2ee_desc_blocked', '为保护端到端加密隐私，默认禁止向外部 AI 模型发送本场聊天、字幕与参会人上下文，您可按需临时授权本场使用。', 'Meeting chat, live transcript, and participant context are withheld until you authorize this session.');
reg('copilot_e2ee_desc_authorized', '已临时授权 AI 助手读取本场 E2EE 会议上下文，退出会议后自动失效，可随时撤销授权。', 'Session context sharing is temporarily authorized for this E2EE meeting.');
reg('copilot_e2ee_auth_btn', '授权本场上下文', 'Authorize Context');
reg('copilot_history_title', '历史会话管理', 'Conversation History');
reg('copilot_history_back', '返回对话', 'Back to Chat');
reg('copilot_history_empty', '暂无历史会话，发起对话后将自动记录在此处。', 'No conversation history yet. Start a chat to save it here.');
reg('copilot_untitled_session', '未命名会话', 'Untitled Conversation');
reg('copilot_session_msgs_fmt', '{0} 条消息', '{0} messages');
reg('copilot_rename_title', '重命名会话', 'Rename Session');
reg('copilot_rename_placeholder', '请输入会话标题', 'Enter session title');
reg('copilot_rename_btn', '重命名', 'Rename');
reg('copilot_delete_btn', '删除', 'Delete');
reg('copilot_empty_in_meeting_title', '会中 AI 副驾助手', 'In-Meeting AI Copilot');
reg('copilot_empty_in_meeting_desc', '• 总结会议聊天、实时字幕、核心结论与待办行动项\n• 诊断当前音视频质量、渲染与网络遥测状态\n• 支持选择 #上下文胶囊或输入 / 触发快捷指令', '• Summarize meeting chat, live transcript, decisions, and action items\n• Diagnose A/V quality and network telemetry\n• Pick #context chips or type / for quick commands');
reg('copilot_empty_lobby_title', '会前大厅 AI 助手', 'Lobby AI Copilot');
reg('copilot_empty_lobby_desc', '• 查询日程、联系人、组织架构与客户端设置\n• 经确认后发起快速会议或按会议号加入会议\n• 支持选择 #上下文胶囊或输入 / 触发快捷指令', '• Check schedule, contacts, org directory, and client preferences\n• Start quick meetings or join by ID after confirmation\n• Pick #schedule context or type / for quick commands');
reg('copilot_sender_me', '我', 'Me');
reg('copilot_sender_assistant', 'AI 助手', 'AI Copilot');
reg('copilot_sender_error', '提示', 'Notice');
reg('copilot_streaming_badge', '生成中…', 'Generating…');
reg('copilot_canceled_badge', '已中断', 'Stopped');
reg('copilot_thinking_title', '思考过程', 'Thinking Process');
reg('copilot_thinking_duration_fmt', '思考过程（{0} 秒）', 'Thinking Process ({0}s)');
reg('copilot_tool_running', '执行中', 'Running');
reg('copilot_tool_pending', '等待确认', 'Awaiting Confirm');
reg('copilot_tool_done', '已完成', 'Done');
reg('copilot_tool_rejected', '已拒绝', 'Declined');
reg('copilot_tool_failed', '失败', 'Failed');
reg('copilot_pending_title', '需确认的写操作', 'Action Requires Confirmation');
reg('copilot_action_status_pending', '待确认', 'Pending');
reg('copilot_action_status_confirmed', '已确认', 'Confirmed');
reg('copilot_action_status_executed', '已执行', 'Executed');
reg('copilot_action_status_rejected', '已拒绝', 'Declined');
reg('copilot_action_status_failed', '失败', 'Failed');
reg('copilot_approve_btn', '确认执行', 'Confirm');
reg('copilot_reject_btn', '取消', 'Cancel');
reg('copilot_copy_btn', '复制', 'Copy');
reg('copilot_copied_btn', '已复制', 'Copied');
reg('copilot_regenerate_btn', '重新生成', 'Regenerate');
reg('copilot_retry_btn', '重试', 'Retry');
reg('copilot_edit_resend_btn', '编辑重发', 'Edit & Resend');
reg('copilot_editing_banner', '正在编辑历史消息并重新发送', 'Editing message to resend');
reg('copilot_processing_hint', 'AI 助手正在处理请求…', 'AI Copilot is processing…');
reg('copilot_context_btn', '# 上下文', '# Context');
reg('copilot_slash_title', '斜杠快捷指令', 'Slash Commands');
reg('copilot_input_placeholder', '输入问题，键入 / 使用快捷指令，或选择 # 上下文…', 'Ask anything, type / for commands, or pick #context…');
reg('copilot_send_btn', '发送', 'Send');
reg('copilot_stop_btn', '停止', 'Stop');
reg('copilot_chip_meeting_chat', '会议聊天', 'Meeting Chat');
reg('copilot_chip_transcript', '实时字幕', 'Transcript');
reg('copilot_chip_telemetry', '网络遥测', 'Telemetry');
reg('copilot_chip_participants', '参会人', 'Participants');
reg('copilot_chip_schedule', '会议日程', 'Schedule');
reg('copilot_chip_default', '上下文', 'Context');
reg('copilot_code_badge', '代码', 'Code');
reg('copilot_new_chat_title', '新对话', 'New Chat');
reg('copilot_generation_stopped', '已停止生成', 'Generation stopped');
reg('copilot_message_limit_note', '已达到单轮最大工具调用次数（{0}）。', 'Reached maximum tool rounds ({0}).');
reg('room_agent_confirm_desc_conflict', '房间内已有字幕代理在运行，确认后将接管房间共享字幕代理。', 'Another room caption agent is active. Confirming will take over room captions.');
reg('room_agent_confirm_desc_start', '开启共享房间字幕代理，为参会成员统一协调并下发实时字幕。', 'Start shared room caption agent to publish live captions across participants.');

// Accessibility Labels (Navigation, Common Actions, Whiteboard, Meeting)
reg('a11y_nav_rail_tab', '导航标签', 'Navigation tab');
reg('a11y_nav_home', '会议', 'Meetings');
reg('a11y_nav_meetings', '会中', 'In Meeting');
reg('a11y_nav_contacts', '通讯录', 'Contacts');
reg('a11y_nav_settings', '设置', 'Settings');
reg('a11y_btn_close', '关闭', 'Close');
reg('a11y_btn_clear', '清除', 'Clear');
reg('a11y_btn_back', '返回', 'Back');
reg('a11y_btn_send', '发送', 'Send');
reg('a11y_btn_more', '更多操作', 'More options');
reg('a11y_avatar_badge', '用户头像', 'User avatar');
reg('a11y_wb_tool_pen', '画笔工具', 'Pen tool');
reg('a11y_wb_tool_highlighter', '荧光笔工具', 'Highlighter tool');
reg('a11y_wb_tool_laser', '激光笔工具', 'Laser pointer tool');
reg('a11y_wb_tool_line', '直线工具', 'Line tool');
reg('a11y_wb_tool_arrow', '箭头工具', 'Arrow tool');
reg('a11y_wb_tool_rect', '矩形工具', 'Rectangle tool');
reg('a11y_wb_tool_ellipse', '椭圆工具', 'Ellipse tool');
reg('a11y_wb_tool_text', '文本工具', 'Text tool');
reg('a11y_wb_tool_eraser', '橡皮擦工具', 'Eraser tool');
reg('a11y_wb_tool_select', '选择与移动工具', 'Select and move tool');
reg('a11y_wb_tool_pan', '拖动画布工具', 'Pan canvas tool');
reg('a11y_wb_undo', '撤销', 'Undo');
reg('a11y_wb_redo', '重做', 'Redo');
reg('a11y_wb_clear', '清空画板', 'Clear board');
reg('a11y_wb_export', '导出白板', 'Export whiteboard');
reg('a11y_wb_zoom_in', '放大画布', 'Zoom in');
reg('a11y_wb_zoom_out', '缩小画布', 'Zoom out');
reg('a11y_wb_zoom_reset', '重置缩放', 'Reset zoom');
reg('a11y_wb_theme_toggle', '切换白板背景主题', 'Toggle whiteboard theme');
reg('a11y_meeting_mic', '麦克风开关', 'Toggle microphone');
reg('a11y_meeting_camera', '摄像头开关', 'Toggle camera');
reg('a11y_meeting_share', '屏幕共享', 'Screen share');
reg('a11y_meeting_chat', '会中聊天', 'Meeting chat');
reg('a11y_meeting_participants', '参会成员', 'Participants');
reg('a11y_meeting_effects', '视频特效与美颜', 'Video effects');
reg('a11y_meeting_danmaku', '实时弹幕', 'Live danmaku');
reg('a11y_meeting_polls', '会议投票', 'Meeting polls');
reg('a11y_meeting_copilot', 'AI 副驾与纪要', 'AI Copilot and minutes');
reg('a11y_meeting_leave', '离开会议', 'Leave meeting');

// Incoming Call Notification & Overlay & Screen Share Floating Bar
reg('call_meeting_invitation_title', '邀请你加入会议', 'Meeting Invitation');
reg('call_meeting_invite_badge', '会议邀请', 'Meeting Invite');
reg('call_incoming_default_caller', '新来电', 'Incoming Call');
reg('call_meeting_invite_body_with_title', '{0} 邀请你加入「{1}」', '{0} invited you to "{1}"');
reg('call_meeting_invite_body_generic', '{0} 发起会议邀请', '{0} · Meeting Invitation');
reg('share_bar_resume', '恢复', 'Resume');
reg('share_bar_pause', '暂停', 'Pause');
reg('share_bar_annotate', '批注', 'Annotate');
reg('share_bar_stop', '结束', 'Stop');

// Meeting Assistant Tools Values, Errors & Previews
reg('tool_val_yes', '是', 'Yes');
reg('tool_val_no', '否', 'No');
reg('tool_val_on', '开启', 'On');
reg('tool_val_off', '关闭', 'Off');
reg('tool_val_muted', '静音', 'Muted');
reg('tool_val_none', '无', 'None');
reg('tool_val_cleared', '已清空', 'Cleared');
reg('tool_val_current_setting', '当前设置', 'Current');
reg('tool_list_sep', '、', ', ');

reg('tool_err_action_unavailable', '当前状态下无法执行该操作。', 'Action is unavailable in the current state.');
reg('tool_err_args_too_long', '工具参数超过 4096 字符上限。', 'Tool arguments exceed 4096 character limit.');
reg('tool_err_invalid_json_args', '工具参数不是有效的 JSON 对象。', 'Invalid JSON arguments.');
reg('tool_err_unsupported_share_quality', '不支持的屏幕共享画质预设。', 'Unsupported screen share quality preset.');
reg('tool_err_unsupported_collab_action', '不支持的协作控制动作。', 'Unsupported collaboration action.');
reg('tool_err_host_only_end_all', '仅主持人可结束全员会议。', 'Only the host can end the meeting for everyone.');
reg('tool_err_host_only_moderation', '仅主持人可在会议中执行管控操作。', 'Host moderation is only available to the host in a meeting.');
reg('tool_err_whiteboard_flag_required', '请至少指定白板锁定或协作写入开关。', 'whiteboard_locked or whiteboard_writers_open is required.');
reg('tool_err_unsupported_moderation_action', '不支持的参会者管控动作。', 'Unsupported moderation action.');
reg('tool_err_unsupported_update_action', '不支持的应用更新操作。', 'Unsupported app update action.');
reg('tool_err_update_package_unavailable', '暂无可用的更新包。', 'Update package is unavailable.');
reg('tool_err_cannot_call_self', '不能向自己发起通话。', 'Cannot call yourself.');
reg('tool_err_invalid_media_type', 'media_type 仅支持 audio 或 video。', 'media_type must be audio or video.');
reg('tool_err_invalid_mirror_mode', '无效的镜像模式取值。', 'Invalid mirror_mode value.');
reg('tool_err_unsupported_video_codec', '不支持的视频编码格式。', 'Unsupported video codec.');
reg('tool_err_unsupported_share_combo', '不支持的屏幕共享分辨率或帧率组合。', 'Unsupported screen share quality preset.');
reg('tool_err_unsupported_theme', '不支持的主题样式。', 'Unsupported theme.');
reg('tool_err_unsupported_audio_route', '不支持的音频输出路由。', 'Unsupported audio route.');
reg('tool_err_pref_field_required', '请至少提供一项需要更新的偏好设置。', 'At least one preference field is required.');
reg('tool_err_already_in_meeting', '当前已在会议中，无法再次入会或发起快速会议。', 'You are already in an active meeting.');
reg('tool_err_join_no_duration', '加入已有会议时不支持传入 duration_minutes。', 'duration_minutes is not valid for join mode.');
reg('tool_err_meeting_id_required', '请提供有效的会议号。', 'meeting_id is required.');
reg('tool_err_quick_no_id_or_pwd', '发起快速会议时不支持传入 meeting_id 或 password。', 'quick_meeting does not accept meeting_id or password.');
reg('tool_err_quick_duration_range', '快速会议时长需在 15~480 分钟之间。', 'duration_minutes must be between 15 and 480.');
reg('tool_err_unsupported_join_mode', '不支持的 join_or_start_meeting 模式。', 'Unsupported join_or_start_meeting mode.');
reg('tool_err_start_time_required', '请提供有效的会议开始时间 start_time。', 'start_time is required.');
reg('tool_err_schedule_duration_range', '会议时长必须在 1~10080 分钟之间。', 'duration_minutes must be between 1 and 10080.');
reg('tool_err_meeting_field_required', '请至少提供一项会议信息修改。', 'At least one meeting field is required.');
reg('tool_err_group_exists', '联系人分组已存在。', 'Contact group already exists.');
reg('tool_err_group_same_name', '新分组名称与当前名称相同。', 'New group name matches current name.');
reg('tool_err_group_duplicate_name', '已有同名联系人分组。', 'Another group already uses that name.');
reg('tool_err_group_sort_negative', 'sort_order 不能为负数。', 'sort_order must be >= 0.');
reg('tool_err_unsupported_group_action', '不支持的分组操作。', 'Unsupported group action.');
reg('tool_err_cannot_edit_self_relation', '不能修改自己的联系人关系。', 'Cannot modify relation with yourself.');
reg('tool_err_contact_not_found', '该用户不在您的好友列表中。', 'Target user is not in your contacts.');
reg('tool_err_unsupported_relation_action', '不支持的联系人关系操作。', 'Unsupported contact relation action.');
reg('tool_err_group_replace_delta_conflict', '不能同时使用全量分组替换与增量增删分组字段。', 'Cannot combine group_ids/group_names with add/remove group fields.');
reg('tool_err_contact_field_required', '请至少提供一项联系人属性变更。', 'At least one contact field update is required.');
reg('tool_err_request_target_required', '请提供目标用户 ID 或搜索关键词。', 'target_user_id or account_or_keyword is required.');
reg('tool_err_cannot_request_self', '不能向自己发送好友申请。', 'Cannot send contact request to yourself.');
reg('tool_err_contact_already_exists', '该用户已经是您的好友。', 'Target user is already in your contacts.');
reg('tool_err_request_id_required', '请提供 request_id 或 from_user_id。', 'request_id or from_user_id is required.');
reg('tool_err_request_not_found', '未找到待处理的对应好友申请。', 'Pending contact request not found.');
reg('tool_err_unsupported_request_action', '不支持的好友申请操作。', 'Unsupported contact request action.');
reg('tool_err_profile_readonly_fields', '工号与职位不支持个人自助修改。', 'Employee ID and job title cannot be self-edited.');
reg('tool_err_profile_field_required', '请至少提供一项需要修改的个人资料字段。', 'At least one profile field is required.');
reg('tool_err_invalid_timestamp', '时间格式无效，请使用 ISO-8601 或 YYYY-MM-DD HH:mm 格式。', 'Invalid timestamp format. Expected ISO-8601 or YYYY-MM-DD HH:mm.');
reg('tool_err_unsupported_repeat_type', '不支持的 repeat_type 重复类型。', 'Unsupported repeat_type.');
reg('tool_err_repeat_end_before_start', 'repeat_end_time 不能早于会议开始时间。', 'repeat_end_time must not precede start_time.');
reg('tool_err_invalid_repeat_unit', '无效的 repeat_unit 单位。', 'Invalid repeat_unit.');
reg('tool_err_repeat_interval_range', 'repeat_interval 需在 1~365 之间。', 'repeat_interval must be between 1 and 365.');
reg('tool_err_repeat_times_range', 'repeat_times 需在 1~1000 之间。', 'repeat_times must be between 1 and 1000.');
reg('tool_err_repeat_days_not_array', 'repeat_days_of_week 必须是整数数组。', 'repeat_days_of_week must be an array.');
reg('tool_err_repeat_day_invalid', 'repeat_days_of_week 包含非法星期值。', 'Invalid day of week.');
reg('tool_err_repeat_day_range', '星期取值需为 0~7。', 'Day of week must be 0..7.');

reg('tool_preview_mic_mute', '将您的麦克风静音', 'Mute your microphone');
reg('tool_preview_mic_unmute', '取消您的麦克风静音', 'Unmute your microphone');
reg('tool_preview_camera_on', '开启您的摄像头', 'Turn your camera ON');
reg('tool_preview_camera_off', '关闭您的摄像头', 'Turn your camera OFF');
reg('tool_preview_send_chat', '发送全员聊天消息：{0}', 'Send public meeting chat: {0}');
reg('tool_preview_stop_share', '停止当前屏幕共享', 'Stop active screen sharing');
reg('tool_preview_activate_whiteboard', '打开协作白板', 'Open collaborative whiteboard');
reg('tool_preview_set_share_quality', '调整屏幕共享画质为 {0} {1}fps', 'Set screen share quality to {0} {1}fps');
reg('tool_preview_end_meeting_all', '为所有参会者结束本场会议', 'End the meeting for all participants');
reg('tool_preview_leave_meeting', '离开当前会议', 'Leave the current meeting');
reg('tool_preview_moderate_unmute_all', '解除全体静音限制，并邀请已静音的参会者开麦', 'Lift the mute restriction for everyone and invite muted participants to unmute');
reg('tool_label_wb_locked', '已锁定', 'Locked');
reg('tool_label_wb_unlocked', '已解锁', 'Unlocked');
reg('tool_label_wb_writers_all', '允许成员批注', 'All can draw');
reg('tool_label_wb_writers_host', '仅主持人批注', 'Host only');
reg('tool_label_all_participants', '全体参会者', 'All participants');
reg('tool_preview_moderate_mic_on', '邀请参会者 {0} 开启麦克风', 'Ask {0} to unmute microphone');
reg('tool_preview_moderate_mic_off', '将参会者 {0} 静音', 'Mute microphone for {0}');
reg('tool_preview_moderate_transfer_host', '将主持人权限移交给 {0}', 'Transfer host role to {0}');
reg('tool_preview_kick_reason_suffix', '（原因：{0}）', ' (reason: {0})');
reg('tool_preview_update_download_ver', '下载客户端更新 v{0}', 'Download app update v{0}');
reg('tool_preview_update_download_latest', '下载最新客户端更新', 'Download latest app update');
reg('tool_preview_update_install_ver', '安装客户端更新 v{0}', 'Install app update v{0}');
reg('tool_preview_update_install_downloaded', '安装已下载的客户端更新', 'Install downloaded app update');
reg('tool_preview_update_cancel', '取消正在进行的更新下载', 'Cancel ongoing app update download');
reg('tool_preview_cancel_schedule_titled', '取消预约会议「{0}」({1})', 'Cancel scheduled meeting "{0}" ({1})');
reg('tool_preview_cancel_schedule_id', '取消预约会议 {0}', 'Cancel scheduled meeting {0}');
reg('tool_preview_invite_meeting', '邀请 {0} 加入当前会议', 'Invite {0} into the active meeting');
reg('tool_preview_call_audio', '向 {0} 发起语音通话', 'Start audio call with {0}');
reg('tool_preview_call_video', '向 {0} 发起视频通话', 'Start video call with {0}');

reg('tool_device_front_camera', '前置摄像头', 'Front Camera');
reg('tool_device_back_camera', '后置摄像头', 'Back Camera');
reg('tool_device_system_mic', '系统麦克风', 'System Microphone');

reg('tool_pref_mic_on_join', '入会默认开启麦克风', 'Mic on join');
reg('tool_pref_camera_on_join', '入会默认开启摄像头', 'Camera on join');
reg('tool_pref_keep_screen_on', '会议中屏幕常亮', 'Keep screen on');
reg('tool_pref_front_camera', '优先使用前置摄像头', 'Prefer front camera');
reg('tool_pref_auto_captions', '入会后自动开启实时字幕', 'Auto captions on join');
reg('tool_pref_live_translate', '启用字幕实时翻译', 'Live caption translation');
reg('tool_pref_auto_minutes', '离会自动保存 AI 纪要', 'Auto-save AI minutes');
reg('tool_pref_share_privacy_shield', '屏幕共享隐私遮罩', 'Screen share privacy shield');
reg('tool_pref_e2ee_all', '会议默认端到端加密', 'Default E2EE for meetings');
reg('tool_pref_e2ee_quick', '快速会议默认端到端加密', 'Default E2EE for quick meetings');
reg('tool_pref_camera_mirror', '本地摄像头镜像', 'Camera mirror');
reg('tool_pref_video_codec', '视频编码格式与策略', 'Video codec');
reg('tool_pref_share_quality', '屏幕共享画质', 'Screen share quality');
reg('tool_pref_theme', '界面主题', 'Theme');
reg('tool_pref_visual_effect', '背景特效', 'Background effects');
reg('tool_pref_panel_opacity', '面板不透明度', 'Panel Opacity');
reg('tool_pref_audio_route', '音频输出设备', 'Audio route');
reg('tool_err_unsupported_visual_effect', '不支持的背景特效模式', 'Unsupported background effect mode');
reg('tool_err_invalid_panel_opacity', '面板不透明度需为 40 到 100 之间的整数', 'Panel opacity must be an integer between 40 and 100');
reg('tool_preview_update_prefs_header', '更新客户端偏好设置：', 'Update client preferences:');

reg('tool_preview_mic_line', '麦克风：{0}', 'Microphone: {0}');
reg('tool_preview_camera_line', '摄像头：{0}', 'Camera: {0}');
reg('tool_preview_join_meeting_line', '加入会议：{0}', 'Join meeting: {0}');
reg('tool_preview_meeting_title_line', '会议主题：{0}', 'Title: {0}');
reg('tool_preview_join_password_provided', '入会密码：（已提供）', 'Password: (provided)');
reg('tool_preview_quick_meeting_header', '立即发起快速会议：', 'Start instant quick meeting:');
reg('tool_preview_title_line', '主题：{0}', 'Title: {0}');
reg('tool_preview_duration_min', '时长：{0} 分钟', 'Duration: {0} min');
reg('tool_preview_start_time_line', '开始时间：{0}（{1}）', 'Start: {0} ({1})');
reg('tool_preview_password_cleared', '密码：已清除', 'Password: Cleared');
reg('tool_preview_password_set', '密码：已设置', 'Password: Set');
reg('tool_schedule_disable_camera', '入会时关闭摄像头', 'Disable camera on join');
reg('tool_schedule_disable_mic', '入会时静音', 'Disable microphone on join');
reg('tool_schedule_allow_early_join', '允许提前入会', 'Allow early join');
reg('tool_preview_kv_line', '{0}：{1}', '{0}: {1}');
reg('tool_preview_invitees_cleared', '受邀人：已清空', 'Invitees: Cleared');
reg('tool_preview_invitees_line', '受邀人：{0}', 'Invitees: {0}');
reg('tool_preview_repeat_line', '重复周期：{0}', 'Repeat: {0}');
reg('tool_preview_update_schedule_header', '更新预约会议 {0}：', 'Update scheduled meeting {0}:');
reg('tool_preview_new_schedule_header', '预约新会议：', 'Schedule new meeting:');

reg('tool_preview_group_create', '创建联系人分组「{0}」', 'Create contact group "{0}"');
reg('tool_preview_group_rename', '将联系人分组「{0}」重命名为「{1}」', 'Rename contact group "{0}" to "{1}"');
reg('tool_preview_group_reorder', '调整联系人分组「{0}」排序为 {1}', 'Reorder contact group "{0}" to position {1}');
reg('tool_preview_group_delete', '删除联系人分组「{0}」', 'Delete contact group "{0}"');
reg('tool_preview_contact_remove', '删除联系人 {0}', 'Remove contact {0}');
reg('tool_label_starred', '星标', 'Starred');
reg('tool_label_remark', '备注', 'Remark');
reg('tool_preview_groups_line', '所属分组：{0}', 'Groups: {0}');
reg('tool_preview_update_contact_header', '更新联系人 {0}：', 'Update contact {0}:');
reg('tool_preview_friend_req_user_greeting', '向 {0} 发送好友申请（附言：{1}）', 'Send friend request to {0} ({1})');
reg('tool_preview_friend_req_user', '向 {0} 发送好友申请', 'Send friend request to {0}');
reg('tool_preview_friend_req_kw_greeting', '向账号「{0}」发送好友申请（附言：{1}）', 'Send friend request to "{0}" ({1})');
reg('tool_preview_friend_req_kw', '向账号「{0}」发送好友申请', 'Send friend request to "{0}"');
reg('tool_preview_friend_req_accept', '同意来自 {0} 的好友申请', 'Accept friend request from {0}');
reg('tool_preview_friend_req_reject', '拒绝来自 {0} 的好友申请', 'Reject friend request from {0}');
reg('tool_label_nickname', '昵称', 'Nickname');
reg('tool_label_email', '邮箱', 'Email');
reg('tool_label_phone', '手机号', 'Phone');
reg('tool_label_signature', '个性签名', 'Signature');
reg('tool_preview_update_profile_header', '修改个人资料：', 'Update my profile:');

reg('tool_repeat_none', '不重复', 'No repeat');
reg('tool_repeat_daily', '每天', 'Daily');
reg('tool_repeat_weekly', '每周', 'Weekly');
reg('tool_repeat_weekdays', '工作日', 'Weekdays');
reg('tool_repeat_monthly', '每月', 'Monthly');
reg('tool_repeat_every_weeks', '每 {0} 周', 'Every {0} week(s)');
reg('tool_repeat_every_months', '每 {0} 月', 'Every {0} month(s)');
reg('tool_repeat_every_days', '每 {0} 天', 'Every {0} day(s)');

reg('tool_default_quick_meeting_owner', '{0}的快速会议', '{0} Quick Meeting');
reg('tool_default_meeting_owner', '{0}的会议', '{0} Meeting');
reg('tool_default_quick_meeting', '快速会议', 'Quick Meeting');
reg('tool_default_meeting', 'Cohavora 会议', 'Cohavora Meeting');

// Video Effects, LUT Presets & AI Diagnostics
reg('effects_beauty_lut_preset', '滤镜预设', 'Filter Preset');
reg('effects_beauty_lut_original', '原色', 'Original');
reg('effects_beauty_lut_natural', '自然', 'Natural');
reg('effects_beauty_lut_clear', '清透', 'Clear');
reg('effects_beauty_lut_warm', '暖阳', 'Warm');
reg('effects_beauty_backlight', '逆光补偿', 'Backlight');
reg('effects_beauty_under_eye', '眼下淡化', 'Under-Eye');
reg('effects_beauty_fine_retouch', '细节微美妆', 'Fine Retouch');
reg('effects_beauty_teeth_whiten', '白牙', 'Teeth Whiten');
reg('effects_beauty_eye_brighten', '亮眼', 'Eye Brighten');
reg('effects_beauty_nasolabial', '法令纹淡化', 'Nasolabial');
reg('effects_settings_lut_natural', '滤镜：自然', 'Filter: Natural');
reg('effects_settings_lut_clear', '滤镜：清透', 'Filter: Clear');
reg('effects_settings_lut_warm', '滤镜：暖阳', 'Filter: Warm');
reg('effects_video_diag_real_model', 'AI 模型已激活', 'AI Model Active');
reg('effects_video_diag_downloading', '模型包下载中', 'Downloading Pack');
reg('effects_video_diag_fallback', '轻量回退', 'Lite Fallback');
reg('effects_compare_original', '长按对比原图', 'Hold to Compare');
reg('effects_compare_active_meeting', '正在对比原图（背景保护保持开启）', 'Original preview (background kept)');
reg('effects_compare_active_plain', '正在对比原图', 'Original preview');
reg('effects_ai_status_ready', 'AI 引擎就绪', 'AI Engine Ready');
reg('effects_ai_status_downloading', '模型下载中…', 'Downloading models…');
reg('effects_ai_status_fallback', '基础模式（点击下载模型）', 'Basic mode (Tap to download)');
reg('effects_preview_cam_off', '摄像头未开启', 'Camera is off');
reg('effects_preview_enable_cam', '开启摄像头以预览', 'Enable Camera Preview');
reg('effects_preview_perm_denied', '需要摄像头权限以实时预览特效', 'Camera permission is needed for live effect preview');
reg('effects_preview_grant_cam', '授权并开启预览', 'Grant & Preview');
reg('effects_switch_camera', '切换摄像头', 'Switch Camera');
reg('effects_vbg_section_title', '背景模式与预设', 'Background & Presets');
reg('effects_vbg_preset_off', '关闭', 'Off');
reg('effects_vbg_preset_blur', '背景虚化', 'Blur');
reg('effects_vbg_preset_studio_blue', '柔光影棚', 'Soft Studio');
reg('effects_vbg_preset_warm_office', '暖色办公', 'Warm Office');
reg('effects_vbg_preset_mint_glass', '薄荷玻璃', 'Mint Glass');

// Dual Workspace Mode & Restart
reg('settings_ws_mode_section', '应用运行模式（重启生效）', 'Application Workspace Mode (Restart Required)');
reg('settings_ws_mode_desc', '选择启动后加载的主工作台界面；为保证音视频与事件流连接安全切换，修改后需重启应用生效。', 'Choose the primary workspace loaded on startup. Restart the app to apply changes cleanly.');
reg('settings_ws_mode_meeting_title', '会议模式', 'Meeting Mode');
reg('settings_ws_mode_meeting_sub', '视频会议、日程预约、互动白板、屏幕共享与 AI 纪要助手', 'Video meetings, schedules, interactive whiteboard, screen share, and AI Copilot');
reg('settings_ws_mode_channel_title', '频道模式', 'Channel Mode');
reg('settings_ws_mode_channel_sub', '低延迟常驻语音频道、社区服务器、文字频道、好友私信与开黑投屏', 'Always-on low-latency voice channels, community servers, text channels, DMs, and screen share');
reg('settings_ws_mode_active_badge', '当前运行', 'Active Now');
reg('settings_ws_mode_pending_badge', '待重启生效', 'Pending Restart');
reg('settings_ws_restart_banner_title', '运行模式已保存，重启后切换至「{0}」', 'Mode saved. Restart to switch to {0}');
reg('settings_ws_restart_banner_body', '点击下方按钮将自动保存配置、断开当前音视频房间并立即安全重启应用。', 'Tap below to flush preferences, drain active media rooms, and restart immediately.');
reg('settings_ws_restart_now_btn', '立即重启应用', 'Restart App Now');
reg('settings_ws_restart_err_cooldown', '重启操作过于频繁，请等待 3 秒后再试（16000064）', 'Restart requested too frequently. Please wait 3 seconds and try again (16000064).');
reg('settings_ws_restart_err_background', '应用当前不在前台顶层，请切回前台后点击重启（16000053）', 'App must be in the foreground to restart (16000053).');
reg('settings_ws_restart_err_generic', '自动重启失败，请手动关闭并重新打开应用：{0}', 'Automatic restart failed. Please close and reopen the app manually: {0}');

// Oopz Community Channel Mode (M5 HarmonyOS)
reg('ch_rail_friends_dm', '好友与私信', 'Friends & Direct Messages');
reg('ch_rail_add_server', '创建或加入服务器', 'Create or Join Server');
reg('ch_rail_self_profile', '个人在线状态与设置', 'My Presence & Settings');
reg('ch_rail_open_settings', '打开应用设置', 'Open Settings');
reg('ch_rail_quick_switcher', '快速切换服务器或频道', 'Quick Switcher');
reg('ch_search_quick_placeholder', '快速搜索好友、私信或频道…', 'Quick search friends, DMs, or channels...');
reg('ch_friends_header_title', '好友与私信', 'Friends & Messages');
reg('ch_friends_filter_online', '在线', 'Online');
reg('ch_friends_filter_all', '全部', 'All');
reg('ch_friends_filter_intimate', '亲密关系', 'Intimate');
reg('ch_friends_filter_requests', '请求', 'Requests');
reg('ch_friends_filter_blocked', '已屏蔽', 'Blocked');
reg('ch_friends_add_btn', '添加好友', 'Add Friend');
reg('ch_friends_add_placeholder', '输入账号、用户 ID 或关键字发送好友申请…', 'Enter account or user ID to send a friend request...');
reg('ch_friends_greeting_placeholder', '附言（选填）', 'Greeting message (optional)');
reg('ch_friends_send_req_btn', '发送申请', 'Send Request');
reg('ch_friends_req_sent_toast', '好友申请已发送', 'Friend request sent');
reg('ch_friends_empty', '当前筛选下暂无联系人', 'No contacts in this filter');
reg('ch_friends_dm_section', '私信会话', 'Direct Messages');
reg('ch_dm_empty', '暂无私信会话，点击右侧好友即可发起聊天', 'No direct messages yet. Select a friend to start chatting.');
reg('ch_dm_system_badge', '系统通知', 'SYSTEM');
reg('ch_dm_input_placeholder', '发送私信给 {0}…', 'Message @{0}...');
reg('ch_dm_send_voice_invite', '发送语音频道邀请卡', 'Send Voice Channel Invite');
reg('ch_friend_action_dm', '发私信', 'Message');
reg('ch_friend_action_pull_voice', '拉进语音', 'Invite to Voice');
reg('ch_friend_action_voice_call', '语音通话', 'Voice Call');
reg('ch_friend_action_video_call', '视频通话', 'Video Call');
reg('ch_friend_action_intimate_on', '设为亲密', 'Mark Intimate');
reg('ch_friend_action_intimate_off', '取消亲密', 'Unmark Intimate');
reg('ch_friend_action_block', '屏蔽', 'Block');
reg('ch_friend_action_unblock', '解除屏蔽', 'Unblock');
reg('ch_friend_badge_intimate', '亲密', 'Intimate');
reg('ch_friend_badge_blocked', '已屏蔽', 'Blocked');
reg('ch_req_accept', '同意', 'Accept');
reg('ch_req_reject', '拒绝', 'Decline');

// Server Header & Channel Tree
reg('ch_guild_id_copied', '已复制服务器 ID：{0}', 'Copied Server ID: {0}');
reg('ch_guild_invite_copied', '已复制邀请码：{0}', 'Copied Invite Code: {0}');
reg('ch_guild_node_default', '低延迟节点', 'Low-Latency Node');
reg('ch_guild_menu_btn', '服务器菜单', 'Server Menu');
reg('ch_guild_copy_id_hint', '点击复制 ID', 'Tap to copy ID');
reg('ch_tree_text_section', '文字频道', 'Text Channels');
reg('ch_tree_voice_section', '语音频道', 'Voice Channels');
reg('ch_tree_add_text_channel', '新建文字频道', 'Create Text Channel');
reg('ch_tree_add_voice_channel', '新建语音频道', 'Create Voice Channel');
reg('ch_tree_live_badge', 'LIVE', 'LIVE');
reg('ch_tree_streaming_badge', '直播', 'LIVE');
reg('ch_tree_join_voice_pill', '进入语音', 'Join');
reg('ch_tree_open_stage_pill', '舞台', 'Stage');
reg('ch_tree_channel_more', '频道选项', 'Channel Options');
reg('ch_tree_member_mic_muted', '已闭麦', 'Mic Muted');
reg('ch_tree_member_deafened', '已听筒静音', 'Deafened');
reg('ch_tree_no_preview', '点击进入频道畅聊', 'Tap to open channel chat');

// Bottom 3-Layer Voice Console
reg('ch_console_idle_node', '语音待命', 'Voice Standby');
reg('ch_console_rtt_fmt', '{0} ms', '{0} ms');
reg('ch_console_rtt_idle', '-- ms', '-- ms');
reg('ch_console_ai_denoise', 'AI 降噪', 'AI Denoise');
reg('ch_console_status_float', '状态浮标', 'Status Float');
reg('ch_console_link_details', '链路详情', 'Link Details');
reg('ch_console_hangup', '断开语音', 'Disconnect Voice');
reg('ch_console_screen_share_start', '屏幕共享', 'Screen Share');
reg('ch_console_screen_share_stop', '停止共享', 'Stop Share');
reg('ch_console_camera', '摄像头', 'Camera');
reg('ch_console_local_record', '本地录制', 'Record');
reg('ch_console_recording_active', '录制中', 'REC');
reg('ch_console_audio_route', '音频路由', 'Audio Route');
reg('ch_console_mode_vad', '语音感应', 'Voice Activity');
reg('ch_console_mode_ptt', '按住说话', 'Push to Talk');
reg('ch_console_ptt_hold_btn', '按住发言', 'Hold to Talk');
reg('ch_console_ptt_talking', '正在发言…', 'Transmitting...');
reg('ch_console_mic_mute', '麦克风闭麦', 'Mute Mic');
reg('ch_console_mic_unmute', '取消闭麦', 'Unmute Mic');
reg('ch_console_deafen_on', '听筒静音', 'Deafen');
reg('ch_console_deafen_off', '恢复听筒', 'Undeafen');
reg('ch_link_sheet_title', '实时语音链路质量', 'Voice Link Telemetry');
reg('ch_link_rtt', '往返延迟 (RTT)', 'Round-Trip Latency');
reg('ch_link_jitter', '网络抖动 (Jitter)', 'Audio Jitter');
reg('ch_link_loss', '丢包率', 'Packet Loss');
reg('ch_link_bitrate', '上下行码率', 'Uplink / Downlink');
reg('ch_link_codec', '音频编解码与传输', 'Codec & Transport');

// Fig 1: Text Channel View & Roster
reg('ch_text_topic_empty', '欢迎在 #{0} 频道交流讨论', 'Welcome to #{0}');
reg('ch_text_search_btn', '搜索频道消息', 'Search Messages');
reg('ch_text_pins_btn', '置顶消息', 'Pinned Messages');
reg('ch_text_invite_btn', '创建频道邀请码', 'Create Invite');
reg('ch_text_roster_toggle', '切换成员花名册', 'Toggle Member Roster');
reg('ch_text_search_placeholder', '输入关键词搜索当前频道消息…', 'Search messages in this channel...');
reg('ch_text_pins_title', '频道置顶消息', 'Pinned Messages');
reg('ch_text_search_results_title', '消息搜索结果', 'Search Results');
reg('ch_text_messages_empty', '还没有消息，发第一条消息打个招呼吧！', 'No messages yet. Say hello to start the conversation!');
reg('ch_text_input_placeholder', '发送消息到 #{0}…', 'Message #{0}...');
reg('ch_text_send_btn', '发送', 'Send');
reg('ch_msg_pinned_badge', '已置顶', 'Pinned');
reg('ch_msg_deleted_placeholder', '该消息已被撤回或删除', 'This message was deleted');
reg('ch_msg_reply_prefix', '回复 @{0}：{1}', 'Replying to @{0}: {1}');
reg('ch_msg_cancel_reply', '取消引用', 'Cancel Reply');
reg('ch_msg_action_reply', '回复', 'Reply');
reg('ch_msg_action_react', '表态', 'React');
reg('ch_msg_action_pin', '置顶', 'Pin');
reg('ch_msg_action_unpin', '取消置顶', 'Unpin');
reg('ch_msg_action_delete', '删除', 'Delete');
reg('ch_msg_voice_invite_title', '语音频道召集令', 'Voice Channel Invite');
reg('ch_msg_voice_invite_join', '立即加入语音', 'Join Voice Now');
reg('ch_msg_voice_invite_joined', '已在当前频道', 'Connected');
reg('ch_roster_online_group', '在线 — {0}', 'ONLINE — {0}');
reg('ch_roster_offline_group', '离线 — {0}', 'OFFLINE — {0}');
reg('ch_roster_owner_badge', '服主', 'Owner');
reg('ch_roster_in_voice_fmt', '语音中 · {0}', 'In Voice · {0}');
reg('ch_roster_drawer_title', '频道成员', 'Channel Members');
reg('ch_voice_blocked_by_call', '当前正在进行 1v1 通话，请先结束通话后再进入语音频道', 'A 1v1 call is in progress. Please end the call before joining a voice channel.');
reg('ch_voice_mic_perm_listen_only', '未授予麦克风权限，已以仅收听静音模式加入语音频道', 'Microphone permission denied. Joined voice channel muted in listen-only mode.');

// Fig 2: Voice / Screen Share Stage View
reg('ch_stage_pure_voice_sub', '纯语音低功耗模式 · 未挂载视频 GPU 表面', 'Pure Voice Mode · Zero GPU Video Surface');
reg('ch_stage_solo_partner_title', '等待好友加入开黑', 'Waiting for Squadmates');
reg('ch_stage_solo_partner_sub', '发送频道邀请卡或从好友列表一键拉人进入当前语音频道', 'Send a voice invite card or pull friends into this room');
reg('ch_stage_send_invite_btn', '发送语音邀请卡到文字频道', 'Post Invite to Text Channel');
reg('ch_stage_back_to_text_fmt', '< # {0}', '< # {0}');
reg('ch_stage_back_to_channels', '< 返回频道列表', '< Channels');
reg('ch_stage_all_members_fmt', '▲ 全部成员 ({0})', '▲ All Members ({0})');
reg('ch_stage_side_chat_btn', '语音房间聊天', 'Voice Side Chat');
reg('ch_stage_sharing_fmt', '{0} 正在共享屏幕', '{0} is sharing screen');
reg('ch_stage_camera_fmt', '{0} 开启了摄像头', '{0} camera feed');
reg('ch_stage_watch_stream_btn', '观看直播', 'Watch Stream');
reg('ch_stage_stop_watching_btn', '退出观看', 'Stop Watching');
reg('ch_stage_speaking_badge', '说话中', 'Speaking');

// DND Menu, Member Menu, Template Wizard & Channel Management Modals
reg('ch_dnd_sheet_title', '免打扰通知设置 — {0}', 'Do Not Disturb — {0}');
reg('ch_dnd_15m', '免打扰 15 分钟', 'Mute for 15 Minutes');
reg('ch_dnd_1h', '免打扰 1 小时', 'Mute for 1 Hour');
reg('ch_dnd_8h', '免打扰 8 小时', 'Mute for 8 Hours');
reg('ch_dnd_24h', '免打扰 24 小时', 'Mute for 24 Hours');
reg('ch_dnd_indefinite', '直到我手动关闭', 'Until I Turn It Back On');
reg('ch_dnd_turn_off', '关闭免打扰（恢复通知）', 'Turn Off Do Not Disturb');
reg('ch_dnd_active_badge', '免打扰已开启', 'DND Active');
reg('ch_channel_follow_on', '关注/星标此频道', 'Star / Follow Channel');
reg('ch_channel_follow_off', '取消星标此频道', 'Unstar Channel');
reg('ch_channel_edit_btn', '编辑频道信息', 'Edit Channel');
reg('ch_channel_delete_btn', '删除此频道', 'Delete Channel');
reg('ch_guild_create_invite_btn', '复制服务器邀请码', 'Copy Server Invite Code');
reg('ch_guild_leave_btn', '退出此服务器', 'Leave Server');
reg('ch_guild_allow_dm_toggle', '允许该服务器成员发私信', 'Allow Direct Messages from Server Members');
reg('ch_guild_suppress_everyone_toggle', '屏蔽 @everyone 全体提醒', 'Suppress @everyone Mentions');

reg('ch_member_menu_title', '成员管理与本地混音', 'Member Audio & Moderation');
reg('ch_member_volume_label', '单用户本地音量（0%–200%）', 'Local User Volume (0%–200%)');
reg('ch_member_volume_gain_fmt', '{0}% · 线性增益 {1}x', '{0}% · Linear Gain {1}x');
reg('ch_member_volume_reset', '重置 100%', 'Reset 100%');
reg('ch_member_local_mute_toggle', '本地静音该成员', 'Mute Member Locally');
reg('ch_member_roles_title', '身份组分配', 'Assign Roles');
reg('ch_member_roles_save', '保存身份组变更', 'Save Roles');
reg('ch_member_kick_voice', '移出当前语音频道', 'Disconnect from Voice Channel');

reg('ch_wizard_title', '选择服务器模板或加入社区', 'Choose Server Template or Join');
reg('ch_wizard_tab_create', '从模板创建服务器', 'Create from Template');
reg('ch_wizard_tab_join', '通过邀请码 / ID 加入', 'Join via Invite / ID');
reg('ch_wizard_templates_header', '6 套内置社区模板', '6 Built-in Templates');
reg('ch_wizard_server_name_label', '服务器名称', 'Server Name');
reg('ch_wizard_server_name_placeholder', '输入你的服务器名称…', 'Enter server name...');
reg('ch_wizard_region_label', '语音加速区域节点', 'Voice Region Node');
reg('ch_wizard_preview_header', '实时模板结构预览', 'Live Template Blueprint');
reg('ch_wizard_preview_text_group', '预设文字频道', 'Preset Text Channels');
reg('ch_wizard_preview_voice_group', '预设语音频道', 'Preset Voice Channels');
reg('ch_wizard_preview_roles_group', '内置管理身份组', 'Built-in Management Roles');
reg('ch_wizard_create_submit', '立即创建服务器', 'Create Server Now');
reg('ch_wizard_join_label', '邀请码或 8 位服务器 ID', 'Invite Code or 8-Digit Server ID');
reg('ch_wizard_join_placeholder', '例如：88481024 或邀请码…', 'e.g. 88481024 or invite code...');
reg('ch_wizard_join_submit', '立即加入服务器', 'Join Server Now');

reg('ch_editor_create_title', '新建频道', 'Create Channel');
reg('ch_editor_edit_title', '编辑频道', 'Edit Channel');
reg('ch_editor_kind_text', '文字频道 (#)', 'Text Channel (#)');
reg('ch_editor_kind_voice', '语音频道 (LIVE)', 'Voice Channel (LIVE)');
reg('ch_editor_name_placeholder', '输入频道名称…', 'Channel name...');
reg('ch_editor_topic_placeholder', '频道主题或公告说明（选填）', 'Channel topic or description (optional)');
reg('ch_editor_limit_label', '语音频道人数上限（0 为不限，默认 50 展示）', 'Voice User Limit (0 = unlimited)');
reg('ch_editor_bitrate_label', '语音码率 (kbps)', 'Audio Bitrate (kbps)');
reg('ch_editor_save_btn', '保存频道', 'Save Channel');
reg('ch_quick_switcher_title', '快速跳转', 'Quick Switcher');
reg('ch_quick_switcher_placeholder', '输入服务器、#文字频道、语音频道或私信昵称…', 'Type server, #channel, voice room, or DM name...');
reg('ch_compact_back_nav', '导航栏', 'Channels');
reg('ch_sticker_fist_pump', '加油冲呀', 'Let\'s Go!');
reg('ch_sticker_laugh_slap', '笑到拍桌', 'LMAO');
reg('ch_sticker_fire_hype', '火力全开', 'On Fire');
reg('ch_sticker_heart_pulse', '疯狂比心', 'Love It');
reg('ch_sticker_party_cheers', '干杯庆祝', 'Cheers!');
reg('ch_sticker_peek_eyes', '暗中观察', 'Peeking');
reg('ch_sticker_trophy_gg', 'GG 拿下', 'GG WP');
reg('ch_sticker_sleep_fish', '摸鱼划水', 'Chilling');
reg('ch_sticker_fallback', '贴纸', 'Sticker');
reg('ch_expose_voice_presence_title', '公开隐藏语音频道参会状态', 'Expose Hidden Voice Presence');
reg(
  'ch_expose_voice_presence_subtitle',
  '开启后允许社区内其他成员查看该语音频道的参会人及屏幕共享标题',
  'Allow other community members to view active participants and screen-share titles'
);

export type RawLocaleLoader = (rawFileName: string) => Array<Array<string>> | null;

export class AppStrings {
  private static currentPreference: AppLanguage = AppLanguage.SYSTEM;
  private static systemLocaleHint: string = '';
  private static rawLoader: RawLocaleLoader | null = null;
  private static activeDynamicLang: string = '';
  private static activeDynamicMap: Map<string, string> = new Map<string, string>();

  public static setRawLocaleLoader(loader: RawLocaleLoader | null): void {
    AppStrings.rawLoader = loader;
    AppStrings.activeDynamicLang = '';
    AppStrings.activeDynamicMap.clear();
    const resolved: string = AppStrings.currentLanguageCode();
    if (resolved !== 'zh' && resolved !== 'en') {
      AppStrings.ensureDynamicLoaded(resolved);
    }
  }

  public static ensureDynamicLoaded(langCode: string): void {
    if (langCode === 'zh' || langCode === 'en') {
      if (AppStrings.activeDynamicLang.length > 0 || AppStrings.activeDynamicMap.size > 0) {
        AppStrings.activeDynamicLang = '';
        AppStrings.activeDynamicMap.clear();
      }
      return;
    }
    if (AppStrings.activeDynamicLang === langCode) {
      return;
    }
    const nextMap: Map<string, string> = new Map<string, string>();
    const loader: RawLocaleLoader | null = AppStrings.rawLoader;
    if (loader !== null) {
      const fileName: string = AppLocale.rawFileNameForCode(langCode);
      const pairs: Array<Array<string>> | null = loader(fileName);
      if (pairs !== null) {
        for (let i: number = 0; i < pairs.length; i++) {
          const entry: Array<string> = pairs[i];
          if (entry.length >= 2) {
            nextMap.set(entry[0], entry[1]);
          }
        }
      }
    }
    AppStrings.activeDynamicMap = nextMap;
    AppStrings.activeDynamicLang = langCode;
  }

  public static setLanguagePreference(pref: AppLanguage, systemHint: string = ''): void {
    AppStrings.currentPreference = pref;
    if (systemHint.length > 0) {
      AppStrings.systemLocaleHint = systemHint;
    }
    const resolved: string = AppLocale.resolveLanguageCode(pref, AppStrings.systemLocaleHint);
    AppStrings.ensureDynamicLoaded(resolved);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, resolved);
  }

  public static currentLanguageCode(): string {
    return AppLocale.resolveLanguageCode(AppStrings.currentPreference, AppStrings.systemLocaleHint);
  }

  public static getForLang(key: string, lang: string): string {
    if (lang === 'zh') {
      const zhVal: string | undefined = ZH_STRINGS.get(key);
      if (zhVal !== undefined) {
        return zhVal;
      }
    } else if (lang !== 'en') {
      AppStrings.ensureDynamicLoaded(lang);
      const dynVal: string | undefined = AppStrings.activeDynamicMap.get(key);
      if (dynVal !== undefined) {
        return dynVal;
      }
    }
    const fallback: string | undefined = EN_STRINGS.get(key);
    return fallback !== undefined ? fallback : key;
  }

  public static getFromModule(
    prefix: string,
    key: string,
    zhMap: Map<string, string>,
    enMap: Map<string, string>,
    langCode: string = AppStrings.currentLanguageCode()
  ): string {
    if (langCode === 'zh') {
      const zhVal: string | undefined = zhMap.get(key);
      if (zhVal !== undefined) {
        return zhVal;
      }
    } else if (langCode !== 'en') {
      AppStrings.ensureDynamicLoaded(langCode);
      const dynVal: string | undefined = AppStrings.activeDynamicMap.get(`${prefix}.${key}`);
      if (dynVal !== undefined) {
        return dynVal;
      }
    }
    const fallback: string | undefined = enMap.get(key);
    return fallback !== undefined ? fallback : key;
  }

  public static getOr(fullKey: string, zhDefault: string, enDefault: string): string {
    const lang: string = AppStrings.currentLanguageCode();
    if (lang === 'zh') {
      return zhDefault;
    }
    if (lang === 'en') {
      return enDefault;
    }
    AppStrings.ensureDynamicLoaded(lang);
    const dynVal: string | undefined = AppStrings.activeDynamicMap.get(fullKey);
    return dynVal !== undefined ? dynVal : enDefault;
  }

  public static formatOr(
    fullKey: string,
    zhTemplate: string,
    enTemplate: string,
    ...args: Array<string | number>
  ): string {
    let text: string = AppStrings.getOr(fullKey, zhTemplate, enTemplate);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }

  public static get(key: string): string {
    return AppStrings.getForLang(key, AppStrings.currentLanguageCode());
  }

  public static format(key: string, ...args: Array<string | number>): string {
    let text: string = AppStrings.get(key);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }
}
