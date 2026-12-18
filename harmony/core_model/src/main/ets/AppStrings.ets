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
reg('grounding_harmony_encoder_ohos_avcodec', '仅硬件编码 (ohos_avcodec)', 'Hardware (ohos_avcodec)');
reg('grounding_audio_route_bluetooth', '蓝牙耳机', 'Bluetooth');
reg('grounding_share_quality_smooth', '流畅优先 (1080p 30fps)', 'Smooth (1080p 30fps)');

// App & Tabs
reg('app_name', 'Cohavora', 'Cohavora');
reg('nav_home', '首页', 'Home');
reg('nav_meetings', '会议', 'Meetings');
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
reg('a11y_nav_home', '首页', 'Home');
reg('a11y_nav_meetings', '会议', 'Meetings');
reg('a11y_nav_contacts', '通讯录', 'Contacts');
reg('a11y_nav_settings', '设置', 'Settings');
reg('a11y_btn_close', '关闭', 'Close');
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

export class AppStrings {
  private static currentPreference: AppLanguage = AppLanguage.SYSTEM;
  private static systemLocaleHint: string = '';

  public static setLanguagePreference(pref: AppLanguage, systemHint: string = ''): void {
    AppStrings.currentPreference = pref;
    if (systemHint.length > 0) {
      AppStrings.systemLocaleHint = systemHint;
    }
    const resolved: 'zh' | 'en' = AppLocale.resolveLanguageCode(pref, AppStrings.systemLocaleHint);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, resolved);
  }

  public static currentLanguageCode(): 'zh' | 'en' {
    return AppLocale.resolveLanguageCode(AppStrings.currentPreference, AppStrings.systemLocaleHint);
  }

  public static get(key: string): string {
    const lang: 'zh' | 'en' = AppStrings.currentLanguageCode();
    const primary: Map<string, string> = lang === 'en' ? EN_STRINGS : ZH_STRINGS;
    const val: string | undefined = primary.get(key);
    if (val !== undefined) {
      return val;
    }
    const fallback: string | undefined = EN_STRINGS.get(key);
    return fallback !== undefined ? fallback : key;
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
