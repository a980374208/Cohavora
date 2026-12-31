// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';
import { MediaEffectsSettingsStrings } from './effects/MediaEffectsSettingsSection';

const SETTINGS_ZH: Map<string, string> = new Map<string, string>();
const SETTINGS_EN: Map<string, string> = new Map<string, string>();

function addSetStr(key: string, zh: string, en: string): void {
  SETTINGS_ZH.set(key, zh);
  SETTINGS_EN.set(key, en);
}

addSetStr('page_root', '设置', 'Settings');
addSetStr('page_profile', '账号与个人资料', 'Profile & Account');
addSetStr('page_general', '常规与外观', 'General & Appearance');
addSetStr('page_av', '音视频与设备', 'Audio & Video');
addSetStr('page_share', '屏幕共享与隐私保护', 'Share & Privacy');
addSetStr('page_security', '安全与端到端加密', 'Security & Privacy');
addSetStr('page_ai', 'AI Copilot 助手', 'AI Copilot');
addSetStr('page_about', '关于与内核诊断', 'About & Diagnostics');
addSetStr('back_btn', '返回', 'Back');

addSetStr('search_placeholder', '搜索设置项、AI 模型、音视频、E2EE…', 'Search settings, AI models, A/V, E2EE…');
addSetStr('search_empty_title', '未找到与「{0}」匹配的设置项', 'No settings matched "{0}"');
addSetStr('search_empty_hint', '支持中英文关键词检索，可点击下方快捷词：', 'Try English/Chinese keywords or tap a quick filter:');
addSetStr('search_results_count', '找到 {0} 项相关设置', '{0} matching setting(s)');
addSetStr('kw_ai_model', 'AI 模型', 'AI Model');
addSetStr('kw_e2ee', '端到端加密', 'E2EE');
addSetStr('kw_audio_route', '音频路由', 'Audio Route');
addSetStr('kw_appearance', '外观主题', 'Theme');
addSetStr('kw_recorder', '本地录制', 'Recording');
addSetStr('kw_kernel_diag', '内核诊断', 'Kernel ABI');

addSetStr('section_account', '账号与协作档案', 'Account');
addSetStr('section_prefs', '会议偏好与音视频', 'Meeting & Media');
addSetStr('section_ai_diag', '智能助手与诊断支持', 'Copilot & Diagnostics');
addSetStr('logout_btn', '退出登录（清除加密凭据）', 'Sign Out (Clear Encrypted Session)');
addSetStr('profile_user_id', '用户 ID', 'User ID');
addSetStr('profile_email', '账号邮箱', 'Email');
addSetStr('profile_minutes_btn', '查看 AI 会议纪要历史', 'Open AI Minutes History');
addSetStr('profile_status_online', '实时在线', 'Online');
addSetStr('edit_profile_link', '编辑资料 ›', 'Edit Profile ›');

addSetStr('appearance_section', '外观主题（实时热切换）', 'Appearance (Live Hot-Swap)');
addSetStr('appearance_system', '跟随系统', 'Follow system');
addSetStr('appearance_obsidian', '沉浸暗夜', 'Obsidian');
addSetStr('appearance_teal', '青岚 Teal', 'Teal');
addSetStr('appearance_light', '商务亮色', 'Business Light');
addSetStr('fx_title', '背景特效', 'Background effects');
addSetStr('fx_off', '简约', 'Simple');
addSetStr('fx_nebula', '环绕星云', 'Nebula');
addSetStr('fx_tide', '星潮', 'Tide');
addSetStr('fx_aurora', '极光帷幕', 'Aurora');
addSetStr('fx_orbit', '星环', 'Orbit');
addSetStr('fx_bokeh', '琉璃光斑', 'Bokeh');
addSetStr('fx_contours', '山海等高线', 'Contours');
addSetStr('fx_custom', '自定义主题包', 'Custom theme');
addSetStr('fx_custom_sub_empty', '未加载自定义 .cohatheme 主题包或分享码', 'No custom .cohatheme package or share code loaded');
addSetStr('fx_custom_loaded_prefix', '当前自定义主题：', 'Loaded theme: ');
addSetStr('fx_custom_unnamed', '自定义主题包', 'Custom theme package');
addSetStr('fx_custom_import_zip', '导入 .cohatheme', 'Import .cohatheme');
addSetStr('fx_custom_import_code', '粘贴分享码', 'Share code');
addSetStr('fx_custom_clear', '清除', 'Clear');
addSetStr('fx_custom_sheet_title', '导入主题分享码', 'Import Theme Share Code');
addSetStr('fx_custom_sheet_desc', '输入或粘贴 cohatheme1: 分享码，将由 C++ 内核校验后实时应用。', 'Enter or paste a cohatheme1: share code to validate with the C++ kernel and apply immediately.');
addSetStr('fx_custom_code_placeholder', '输入或粘贴 cohatheme1:... 分享码', 'Enter or paste cohatheme1:... share code');
addSetStr('fx_custom_apply', '校验并应用', 'Validate & Apply');
addSetStr('fx_custom_paste_empty', '剪贴板为空，请复制 cohatheme1: 分享码后重试', 'Clipboard is empty');
addSetStr('fx_custom_pasted_toast', '已从剪贴板粘贴分享码', 'Share code pasted from clipboard');
addSetStr('fx_custom_applied_toast', '已应用自定义主题', 'Custom theme applied');
addSetStr('fx_custom_cleared_toast', '已清除自定义主题', 'Custom theme cleared');
addSetStr('fx_custom_read_failed', '无法读取主题文件，或大小超过 20 MB 限制', 'Failed to read theme file or size exceeds 20 MB limit');
addSetStr('fx_custom_save_failed', '主题文件保存失败，未更改当前主题', 'Failed to save theme file; current theme unchanged');
addSetStr('fx_custom_invalid_prefix', '主题校验失败：', 'Invalid theme: ');
addSetStr('fx_panel_opacity_label', '面板不透明度', 'Panel Opacity');
addSetStr('fx_panel_opacity_simple_hint', '简约模式下固定为不透明背景；切换动态背景特效后生效', 'Fixed to opaque surfaces in Simple mode; takes effect with dynamic effects');
addSetStr('fx_panel_opacity_search_sub', '调节卡片、顶栏、输入框与底栏的半透明玻璃通透度（40%–100%）', 'Adjust translucency of glass cards, headers, inputs, and navigation bar (40%–100%)');
addSetStr('fx_idle_power_save_title', '背景静置节能', 'Background idle power saving');
addSetStr('fx_idle_power_save_sub', '静置时暂停背景渲染以省电，触摸或切页时刷新；关闭后持续流畅播放', 'Pause background rendering while idle to save battery; disable for continuous motion');
addSetStr('language_section', '界面语言', 'App Language');
addSetStr('language_system', '跟随系统', 'Follow System');
addSetStr('language_system_sub', '根据系统区域自动选择简体中文或 English', 'Automatically follow system locale');
addSetStr('language_zh', '简体中文', '简体中文');
addSetStr('language_zh_sub', '始终使用简体中文界面', 'Always display 简体中文');
addSetStr('language_en', 'English', 'English');
addSetStr('language_en_sub', '始终使用 English 界面', 'Always display English');
addSetStr('join_defaults_section', '入会默认行为', 'Join Defaults');
addSetStr('auto_mic_title', '入会默认开启麦克风', 'Microphone On at Join');
addSetStr('auto_mic_sub', '加入会议室后自动发布本地音频流', 'Publish audio track immediately upon joining');
addSetStr('auto_cam_title', '入会默认开启摄像头', 'Camera On at Join');
addSetStr('auto_cam_sub', '加入会议室后自动开启前置视频采集', 'Publish front camera video upon joining');
addSetStr('auto_speaker_title', '默认使用扬声器外放', 'Speakerphone by Default');
addSetStr('auto_speaker_sub', '未连接蓝牙/有线耳机时优先外放', 'Use speaker when no headset is connected');
addSetStr('combo_custom', '自定义', 'Custom');
addSetStr('network_hud_title', '显示网络 QoS 悬浮指标', 'Show Network QoS HUD');
addSetStr('network_hud_sub', '会中展示 RTT、丢包与实时码率统计', 'Display live RTT, packet loss, and bitrate overlay');

addSetStr('av_tab_video', '视频与编码', 'Video & Encoder');
addSetStr('av_tab_audio', '音频与录制', 'Audio & Recorder');
addSetStr('camera_preview_title', '摄像头本地预览', 'Local Camera Preview');
addSetStr('camera_preview_start', '开启预览', 'Start Preview');
addSetStr('camera_preview_stop', '停止预览', 'Stop Preview');
addSetStr('camera_preview_in_meeting', '正在展示会中 NativeVideoXComponent 实时画面', 'Rendering live meeting NativeVideoXComponent stream');
addSetStr('camera_preview_hw_ok', 'CameraKit 硬件摄像头就绪', 'CameraKit hardware ready');
addSetStr('camera_preview_hw_missing', '未检测到物理摄像头（可在真机/外接摄像头下测试）', 'No physical camera detected');
addSetStr('camera_mirror_title', '本地前置镜像翻转', 'Mirror Local Camera');
addSetStr('camera_mirror_sub', '仅作用于本地自拍预览，不影响远端画面', 'Affects local self-view only');
addSetStr(
  'channel_show_camera_btn_title',
  '在语音频道控制台显示摄像头按钮',
  'Show Camera Button in Voice Channel Console'
);
addSetStr(
  'channel_show_camera_btn_sub',
  '频道模式默认隐藏，开启后可在语音控制台中快速开关摄像头',
  'Hidden by default in Channel Mode; enable to toggle camera in the voice console'
);
addSetStr('video_quality_section', '视频采集分辨率档位', 'Video Quality Preset');
addSetStr('video_encoder_section', '软硬编加速策略 (C++ Kernel)', 'Encoder Acceleration Policy');
addSetStr('enc_badge_hw_ready', 'HW + SW 就绪', 'HW + SW Ready');
addSetStr('enc_badge_sw_only', '仅软件编码', 'Software Only');
addSetStr('enc_hw_missing_hint', '当前设备未探测到硬件视频编码器，严格硬编模式下 H.264/H.265 将不可用，仅可使用软件编码。', 'No hardware video encoder detected; H.264/H.265 require Auto or Software mode.');
addSetStr('enc_auto', 'auto · 自动优选（硬编优先 + 软编回退）', 'auto · Adaptive (HW First + SW Fallback)');
addSetStr('enc_software', 'software · 强制软件编码 (OpenH264/libvpx/libaom/系统SW)', 'software · Software Only');
addSetStr('enc_avcodec', 'ohos_avcodec · 仅用硬件编码 (关闭软编回退)', 'ohos_avcodec · Hardware Only');
addSetStr('video_codec_pref_section', '视频编码格式偏好', 'Preferred Video Codec');
addSetStr('codec_auto_title', 'Auto · 自动协商优选', 'Auto · Adaptive');
addSetStr('codec_auto_desc', '具备硬件能力时优先 H.264 硬编，弱网或兼容场景自动协商', 'Prioritizes H.264 HW when available, or adapts automatically.');
addSetStr('codec_h264_title', 'H.264 (AVC)', 'H.264 (AVC)');
addSetStr('codec_h264_desc', '兼容性最佳；有硬编时优先 OHOS AVCodec 硬编，否则自动回退 OpenH264/系统软编', 'Best compatibility; OHOS AVCodec HW first with OpenH264/SW fallback.');
addSetStr('codec_h265_title', 'H.265 (HEVC)', 'H.265 (HEVC)');
addSetStr('codec_h265_desc', '高压缩比节能编码（单流）；优先 OHOS HEVC 硬编，无硬编时尝试系统软编', 'High efficiency single-stream; OHOS HEVC HW or system SW.');
addSetStr('codec_vp8_title', 'VP8 · 软件编码 (libvpx)', 'VP8 · Software (libvpx)');
addSetStr('codec_vp8_desc', '通用软件编码，弱网抗丢包表现稳定，所有设备通用', 'Universal software encoding on all devices.');
addSetStr('codec_vp9_title', 'VP9 · 清晰度优先 (libvpx)', 'VP9 · Clarity (libvpx)');
addSetStr('codec_vp9_desc', '适合桌面/屏幕共享高清画质，支持 SVC 时域分层', 'Sharp software encoding for video & screen sharing with SVC.');
addSetStr('codec_av1_title', 'AV1 · 新一代高压缩 (libaom)', 'AV1 · Software (libaom)');
addSetStr('codec_av1_desc', '低带宽下提供更佳清晰度（CPU 占用较高）', 'Higher compression efficiency via libaom (higher CPU load).');
addSetStr('audio_route_section', '通信音频路由', 'Audio Output Route');
addSetStr('audio_route_system_desc', '由系统自动选择扬声器、听筒或已连接外设', 'Automatically follow system output device');
addSetStr('audio_route_speaker_desc', '使用设备扬声器外放', 'Route audio through device speaker');
addSetStr('audio_route_earpiece_desc', '使用听筒私密通话', 'Route audio through earpiece');
addSetStr('audio_route_external_desc', '使用已连接的外部音频设备', 'Route audio through connected external device');
addSetStr('mic_test_title', '麦克风实时电平测试', 'Microphone Live Level Test');
addSetStr('mic_test_start', '开始测试', 'Start Mic Test');
addSetStr('mic_test_stop', '停止测试', 'Stop Mic Test');
addSetStr('speaker_test_title', '扬声器试听测试音', 'Speaker Tone Test');
addSetStr('speaker_test_start', '播放提示音', 'Play Test Tone');
addSetStr('speaker_test_stop', '停止播放', 'Stop Tone');
addSetStr('dsp_section', '音频前处理 (DSP)', 'Audio Processing');
addSetStr('dsp_ns', '智能降噪 (NS)', 'Noise Suppression');
addSetStr('dsp_agc', '自动增益控制 (AGC)', 'Auto Gain Control');
addSetStr('dsp_aec', '回声消除 (AEC)', 'Echo Cancellation');
addSetStr('recorder_section', '本地 WAV 录制器与设备自检', 'Local WAV Recorder & Prejoin Check');
addSetStr('recorder_phase_idle', '空闲待命', 'Idle');
addSetStr('recorder_phase_recording', '正在录制 WAV', 'Recording WAV');
addSetStr('recorder_phase_paused', '已暂停', 'Paused');
addSetStr('recorder_phase_error', '录制异常', 'Error');
addSetStr('device_check_btn', '运行设备自检', 'Run Prejoin Check');

addSetStr('sec_e2ee_title', '默认启用端到端加密 (E2EE)', 'Enable E2EE by Default');
addSetStr('sec_e2ee_sub', '所有参会者使用同一共享口令协商 AES-GCM 帧密钥', 'Encrypt media frames using shared AES-GCM key');
addSetStr('sec_backend_label', '原生 FrameCryptor 后端', 'Native FrameCryptor Backend');
addSetStr('sec_ready', '已就绪', 'Available');
addSetStr('sec_unavailable', '未启用', 'Unavailable');
addSetStr('sec_room_status_title', '当前会议 E2EE 密钥与指纹诊断', 'Active Room E2EE & Fingerprint Diagnostics');
addSetStr('sec_no_room', '当前未加入会议 · 仅校检本地后端可用性', 'Not in a meeting · showing local backend readiness');
addSetStr('sec_key_input_label', '设置 / 恢复当前会议密钥', 'Apply / Recover Active Room Key');
addSetStr('sec_key_apply_btn', '应用到会中', 'Apply Key');
addSetStr('sec_key_applied', '已向 C++ 内核下发新 E2EE 密钥并请求密钥恢复', 'Applied E2EE key and requested recovery in C++ kernel.');
addSetStr('sec_key_invalid', '密钥须为 1 至 4096 位可打印 ASCII 字符', 'Passphrase must be 1..4096 printable ASCII characters.');
addSetStr('sec_keystore_note', '本地登录会话受 @kit.AssetStoreKit 与 HUKS AES-256-GCM 硬件密钥库保护。', 'Saved credentials are protected by AssetStoreKit and HUKS AES-256-GCM.');

addSetStr('ai_endpoint_label', 'OpenAI 兼容接口地址', 'OpenAI-Compatible Endpoint URL');
addSetStr('ai_apikey_label', 'API 密钥 (Bearer Token)', 'API Key (Bearer Token)');
addSetStr('ai_model_label', '对话模型名称', 'Model Name');
addSetStr('ai_fetch_models', '获取模型', 'Fetch Models');
addSetStr('ai_fetching', '获取中…', 'Fetching…');
addSetStr('ai_filter_placeholder', '筛选已拉取的模型…', 'Filter fetched models…');
addSetStr('ai_fetch_err_endpoint', '请先填写有效的 HTTPS 接口地址', 'Please enter a valid endpoint URL first.');
addSetStr('ai_fetch_err_failed', '拉取模型失败，请检查地址与密钥', 'Failed to fetch models. Check endpoint URL and API key.');
addSetStr('ai_fetch_ok', '已拉取 {0} 个模型，点击下方列表即可选中', 'Fetched {0} model(s). Tap an item below to select.');
addSetStr('whisper_section', '语音转写云端回退 (Whisper)', 'Whisper Cloud ASR Fallback');
addSetStr('whisper_url_label', 'Whisper 转写地址', 'Whisper Endpoint URL');
addSetStr('whisper_key_label', 'Whisper API 密钥', 'Whisper API Key');
addSetStr('ai_minutes_history_btn', '打开 AI 会议纪要历史', 'Open AI Minutes History');

addSetStr('about_version_section', '应用版本与在线更新', 'Version & Updates');
addSetStr('check_update_btn', '检查更新', 'Check for Updates');
addSetStr('kernel_section', 'C++ 内核 ABI 与能力位图', 'C++ Kernel ABI & Capabilities');
addSetStr('reprobe_btn', '重新探针检测', 'Re-Probe');
addSetStr('diag_export_btn', '导出诊断包', 'Export Diagnostics');
addSetStr('diag_copy_btn', '复制脱敏报告', 'Copy Redacted Report');
addSetStr('diag_copied_toast', '已复制脱敏诊断摘要到剪贴板', 'Copied redacted diagnostics summary');
addSetStr('diag_events_section', '最近异常与诊断留证 ({0})', 'Recent Diagnostic Evidence ({0})');
addSetStr('diag_no_events', '暂无近期运行期异常记录', 'No recent diagnostic events recorded.');
addSetStr('profile_edit_section', '编辑个人资料', 'Edit Profile');
addSetStr('profile_nickname_label', '显示昵称', 'Display Name');
addSetStr('profile_phone_label', '联系电话', 'Phone');
addSetStr('profile_sig_label', '个性签名', 'Signature');
addSetStr('profile_save_btn', '保存资料到服务端', 'Save Profile');
addSetStr('profile_saved_toast', '个人资料已保存并同步', 'Profile updated');
addSetStr('profile_save_failed_toast', '个人资料保存失败', 'Failed to update profile');
addSetStr('profile_pwd_section', '账号安全 / 修改登录密码', 'Account Security / Change Login Password');
addSetStr('profile_pwd_current', '当前密码', 'Current password');
addSetStr('profile_pwd_new', '新密码（6~16 位）', 'New password (6-16 chars)');
addSetStr('profile_pwd_confirm', '确认新密码', 'Confirm new password');
addSetStr('profile_pwd_submit', '确认修改密码', 'Update Password');
addSetStr('profile_pwd_saving', '正在修改密码…', 'Updating password...');
addSetStr('profile_pwd_success', '登录密码已修改，当前会话保持在线', 'Password updated. Current session remains signed in.');
addSetStr('profile_pwd_failed', '修改登录密码失败', 'Failed to update password');
addSetStr('profile_pwd_err_current', '请输入当前登录密码', 'Please enter your current password');
addSetStr('profile_pwd_err_length', '新密码长度需为 6~16 个字符', 'New password must be 6-16 characters');
addSetStr('profile_pwd_err_mismatch', '两次输入的新密码不一致', 'New passwords do not match');
addSetStr('profile_pwd_err_same', '新密码不能与当前密码相同', 'New password must differ from the current password');
addSetStr('profile_pwd_guest_disabled', '访客会话或未登录状态下不支持修改登录密码', 'Password changes are unavailable for guest or signed-out sessions');
addSetStr('sec_account_card_title', '账号登录密码', 'Login Password');
addSetStr('sec_account_pwd_sub', '验证当前密码后更新登录密码，不影响当前在线会话', 'Verify current password and update login password cleanly');
addSetStr('sec_account_pwd_btn', '前往修改登录密码', 'Change Login Password');
addSetStr('sec_biometric_title', '指纹 / 面容快捷登录', 'Fingerprint / Face Quick Sign-In');
addSetStr('sec_biometric_sub_ready', '开启后可通过本机指纹或面容快速解锁已保存的登录会话', 'Unlock your saved session quickly with device fingerprint or face');
addSetStr('sec_biometric_sub_unavail', '当前设备尚未录入指纹或面容，请先在系统设置中录入', 'No fingerprint or face enrolled. Please enroll in system settings first.');
addSetStr('sec_biometric_sub_guest', '访客或未登录状态不支持开启生物识别快捷登录', 'Biometric quick sign-in is unavailable for guest or signed-out sessions');
addSetStr('sec_biometric_badge_on', '已开启', 'Enabled');
addSetStr('sec_biometric_badge_off', '未开启', 'Off');
addSetStr('logout_sheet_title', '选择退出方式', 'Choose Sign-Out Option');
addSetStr('logout_sheet_desc', '当前账号已开启指纹 / 面容快捷登录。你可以仅锁定当前会话并保留指纹登录，或彻底注销并抹除本机凭据。', 'Biometric quick sign-in is enabled. You can lock this session to keep biometric sign-in, or sign out completely and clear local credentials.');
addSetStr('logout_keep_biometric_btn', '退出并保留指纹 / 面容登录（推荐）', 'Sign Out & Keep Biometric Sign-In (Recommended)');
addSetStr('logout_wipe_all_btn', '彻底退出并清除本机凭据', 'Sign Out & Clear Local Credentials');
addSetStr('search_sec_biometric_title', '指纹 / 面容快捷登录', 'Fingerprint / Face Quick Sign-In');
addSetStr('search_sec_biometric_sub', '在安全设置中管理生物识别解锁与本地凭据保护', 'Manage biometric unlock and local credential protection');
addSetStr('search_profile_pwd_title', '修改登录密码', 'Change Login Password');
addSetStr('search_profile_pwd_sub', '验证当前密码并设置新的 6~16 位登录密码', 'Verify current password and set a new 6-16 character password');
addSetStr('keep_screen_on_title', '会中保持屏幕常亮', 'Keep Screen On in Meeting');
addSetStr('keep_screen_on_sub', '视频会议或共享期间禁止系统自动息屏', 'Prevent auto sleep during active meetings');
addSetStr('prefer_front_cam_title', '默认优先使用前置摄像头', 'Prefer Front Camera by Default');
addSetStr('prefer_front_cam_sub', '开启视频通话或预览时的默认镜头方向', 'Use front camera initially when enabling video');
addSetStr('camera_flip_preview_btn', '翻转镜头', 'Flip Camera');
addSetStr('camera_beauty_btn', '美颜', 'Beauty');
addSetStr('loopback_test_title', '3 秒麦克风回环测试', '3s Mic Loopback Self-Test');
addSetStr('loopback_start_btn', '录音 3s 并回放', 'Record 3s & Play');
addSetStr('loopback_stop_btn', '停止回环', 'Stop Loopback');
addSetStr('loopback_phase_recording', '正在采音 (3s)...', 'Recording 3s...');
addSetStr('loopback_phase_playing', '正在回放录音...', 'Playing back...');
addSetStr('loopback_phase_done', '回环测试完成，音路正常', 'Loopback test complete');
addSetStr('share_audio_title', '共享系统声音', 'Capture System Audio');
addSetStr('share_audio_sub', '屏幕共享时同步传输设备媒体声音', 'Broadcast device playback audio while sharing');
addSetStr('share_privacy_title', '窗口隐私防护遮罩', 'Privacy Window Shield');
addSetStr('share_privacy_sub', '保护敏感页面及密码弹窗免于截屏采集', 'Mask sensitive windows from screen capture');
addSetStr('share_call_title', '共享期间来电防打扰', 'Incoming Call Shield');
addSetStr('share_call_sub', '共享中来电仅静默提醒，不遮挡屏幕内容', 'Suppress fullscreen call takeover while sharing');
addSetStr('share_floating_title', '显示悬浮控制条', 'Floating Control Bar');
addSetStr('share_floating_sub', '退后台或共享期间保持快捷暂停/停止面板', 'Keep mini floating controller during share');
addSetStr('share_clarity_title', '高分辨率清晰模式 (1440p)', 'High Clarity Preset (1440p)');
addSetStr('share_clarity_sub', '文档与代码演示优先清晰度，关闭则优先 30fps 流畅', 'Prefer crisp resolution; off prioritizes 30fps smoothness');
addSetStr('share_skip_title', '下次直接开始共享不弹提示', 'Skip Pre-Share Confirmation');
addSetStr('share_skip_sub', '记住以上选择并一键开播共享', 'Remember options and start screen share immediately');
addSetStr('sec_trust_ca_title', '信任系统及用户自建 CA 证书', 'Trust User-Installed CA Certificates');
addSetStr('sec_trust_ca_sub', '适用于内网企业私有 CA HTTPS/WSS 服务部署', 'Allow enterprise user-installed TLS root certificates');
addSetStr('sec_preset_key_title', '会前预设 E2EE 加密口令', 'Preset Room E2EE Passphrase');
addSetStr('sec_preset_key_sub', '使用 @kit.AssetStoreKit/HUKS 隔离保存，开启 E2EE 入会时自动带入', 'Stored in hardware keystore; auto-applied when joining E2EE rooms');
addSetStr('sec_preset_key_placeholder', '留空则在每次加密入会时弹窗输入', 'Leave empty to prompt per encrypted room');
addSetStr('ai_asr_section', '实时语音识别与 Copilot 协作策略', 'Speech Recognition & Copilot Automation');
addSetStr('ai_asr_mode_label', '语音转写引擎模式', 'ASR Engine Mode');
addSetStr('ai_asr_offline', '端侧离线多路', 'Offline Multi-Speaker');
addSetStr('ai_asr_system', '系统 CoreSpeechKit', 'System CoreSpeech');
addSetStr('ai_asr_whisper', '云端 Whisper', 'Whisper HTTP');
addSetStr('ai_auto_captions_title', '入会后自动开启实时字幕', 'Auto-Start Captions on Join');
addSetStr('ai_translate_title', '开启实时双语字幕翻译', 'Live Bilingual Translation');
addSetStr('ai_translate_lang_label', '目标翻译语种 (如 en / zh-CN / ja)', 'Target Translation Language (e.g. en / zh-CN / ja)');
addSetStr('ai_auto_minutes_title', '退会时自动总结保存会议纪要', 'Auto-Generate Minutes on Leave');
addSetStr('ai_allow_actions_title', '允许 AI Copilot 执行会中控制工具', 'Allow Copilot Meeting Actions');
addSetStr('ai_allow_account_tools_title', '允许 AI Copilot 访问账号日程与通讯录工具', 'Allow Copilot Schedule & Contacts Tools');
addSetStr('update_downloading_inline', '下载更新中 {0}%', 'Downloading update {0}%');
addSetStr('update_download_btn', '立即下载', 'Download');
addSetStr('update_cancel_btn', '取消下载', 'Cancel');
addSetStr('update_install_btn', '导出 / 安装更新', 'Install / Export');

addSetStr('common_cancel', '取消', 'Cancel');
addSetStr('common_confirm', '确认', 'Confirm');
addSetStr('common_paste', '粘贴', 'Paste');
addSetStr('common_clear', '清除', 'Clear');
addSetStr('common_save', '保存', 'Save');
addSetStr('common_close', '关闭', 'Close');

addSetStr('ai_subtab_config', '对话配置', 'Chat Config');
addSetStr('ai_subtab_speech', '语音转写', 'Speech & ASR');
addSetStr('ai_subtab_copilot', '智能协作', 'Copilot & Subtitles');
addSetStr('ai_readiness_title', 'AI 配置就绪概览', 'AI Readiness Overview');
addSetStr('ai_readiness_ready', '已就绪', 'Ready');
addSetStr('ai_readiness_partial', '待配置', 'Needs Setup');
addSetStr('ai_readiness_chat_ok', '对话: {0}', 'Chat: {0}');
addSetStr('ai_readiness_chat_missing', '对话: 未配置端点', 'Chat: No endpoint');
addSetStr('ai_readiness_speech_follow', '转写: 复用对话配置', 'Speech: Follow chat');
addSetStr('ai_readiness_speech_ok', '转写: {0}', 'Speech: {0}');
addSetStr('ai_readiness_speech_device', '转写: 端侧本地识别', 'Speech: On-device ASR');
addSetStr('ai_readiness_key_saved', '密钥已存', 'Key Ready');
addSetStr('ai_readiness_key_empty', '未设密钥', 'No Key');
addSetStr('ai_back_to_caller_hint', '完成 AI 配置后点击左上角返回即可回到调用界面', 'Tap Back in the top bar when finished to return to caller');

addSetStr('ai_profiles_section', '多配置档管理', 'Configuration Profiles');
addSetStr('ai_profile_active_label', '当前对话配置档', 'Active Chat Profile');
addSetStr('ai_speech_profile_active_label', '当前语音配置档', 'Active Speech Profile');
addSetStr('ai_profile_unnamed', '配置档 {0}', 'Profile {0}');
addSetStr('ai_profile_default_name', '默认配置档', 'Default Profile');
addSetStr('ai_profile_new_btn', '新建', 'New');
addSetStr('ai_profile_dup_btn', '复制', 'Duplicate');
addSetStr('ai_profile_del_btn', '删除', 'Delete');
addSetStr('ai_profile_name_label', '配置档名称', 'Profile Name');
addSetStr('ai_profile_name_placeholder', '例如：智谱日常 / DeepSeek 推理', 'e.g. Zhipu Daily / DeepSeek Reasoner');
addSetStr('ai_profile_picker_title', '选择对话配置档', 'Select Chat Profile');
addSetStr('ai_speech_profile_picker_title', '选择语音配置档', 'Select Speech Profile');
addSetStr('ai_profile_new_title', '新建配置档', 'New Profile');
addSetStr('ai_profile_new_desc', '将创建一份独立的端点、模型与密钥配置档（最多 12 个）', 'Creates an isolated profile with its own endpoint, model and key (max 12)');
addSetStr('ai_profile_del_title', '删除当前配置档？', 'Delete Active Profile?');
addSetStr('ai_profile_del_desc', '将移除配置档「{0}」及其已存密钥，此操作不可撤销。', 'Removes profile "{0}" and its stored secret. This cannot be undone.');
addSetStr('ai_profile_limit_toast', '配置档数量已达上限 (12)', 'Maximum of 12 profiles reached');

addSetStr('ai_preset_section', '服务商预设与协议', 'Provider Presets & Protocol');
addSetStr('ai_preset_btn', '服务商一键预设', 'Provider Presets');
addSetStr('ai_preset_matched', '已匹配：{0}', 'Matched: {0}');
addSetStr('ai_preset_custom', '自定义接口', 'Custom Provider');
addSetStr('ai_preset_picker_title', '选择对话服务商预设', 'Choose Chat Provider Preset');
addSetStr('ai_speech_preset_picker_title', '选择语音转写服务商预设', 'Choose Speech Provider Preset');
addSetStr('ai_preset_loopback_hint', '支持本地回环免密调试（例如 Ollama）：{0}', 'Local loopback supported (no key required): {0}');
addSetStr('ai_preset_loopback_apply', '填入 Ollama 示例', 'Fill Ollama Example');
addSetStr('ai_protocol_label', 'AI 协议兼容格式', 'Protocol Dialect');
addSetStr('ai_protocol_picker_title', '选择 AI 协议格式', 'Select Protocol Dialect');
addSetStr('ai_protocol_openai_chat', 'OpenAI Chat Completions', 'OpenAI Chat Completions');
addSetStr('ai_protocol_openai_chat_sub', '兼容标准 /v1/chat/completions 流式对话', 'Standard /v1/chat/completions SSE streaming');
addSetStr('ai_protocol_openai_responses', 'OpenAI Responses API', 'OpenAI Responses API');
addSetStr('ai_protocol_openai_responses_sub', '兼容新版 /v1/responses 推理与工具调用', 'Modern /v1/responses streaming & reasoning');
addSetStr('ai_protocol_anthropic', 'Anthropic Messages', 'Anthropic Messages');
addSetStr('ai_protocol_anthropic_sub', '使用 x-api-key 与 /v1/messages 原生协议', 'Native Claude /v1/messages with x-api-key');
addSetStr('ai_protocol_gemini', 'Google Gemini Native', 'Google Gemini Native');
addSetStr('ai_protocol_gemini_sub', '使用 x-goog-api-key 与 streamGenerateContent', 'Gemini streamGenerateContent with x-goog-api-key');
addSetStr('ai_endpoint_preview', '实际请求预览：{0}', 'Effective URL: {0}');
addSetStr('ai_settings_models_url_preview', '模型列表接口预览：{0}', 'Models list URL preview: {0}');
addSetStr('ai_endpoint_invalid', '请输入有效的 HTTPS 地址，或本机回环 HTTP（如 {0}）', 'Enter a valid HTTPS URL, or loopback HTTP (e.g. {0})');
addSetStr('ai_speech_endpoint_invalid', '请输入有效的 HTTPS / WSS 地址，或本机回环 HTTP / WS（如 {0}）', 'Enter a valid HTTPS / WSS URL, or loopback HTTP / WS (e.g. {0})');
addSetStr('ai_endpoint_placeholder', 'https://open.bigmodel.cn/api/paas/v4', 'https://api.openai.com/v1');

addSetStr('ai_key_section_sub', '已保存密钥不会回填到输入框；输入新密钥点击保存即可覆盖', 'Saved keys are never prefilled here. Type a new key to overwrite or manage policy.');
addSetStr('ai_key_draft_placeholder', '输入新 API Key（留空则保持当前已存密钥）', 'Enter new API key (leave empty to keep saved key)');
addSetStr('ai_key_status_encrypted', '已加密保存 (AssetStore/HUKS)', 'Encrypted (AssetStore/HUKS)');
addSetStr('ai_key_status_session', '仅内存会话有效', 'Session Memory Only');
addSetStr('ai_key_status_empty', '未配置密钥', 'No Key Saved');
addSetStr('ai_key_status_draft', '有未保存草稿', 'Unsaved Draft');
addSetStr('ai_key_save_btn', '保存密钥', 'Save Key');
addSetStr('ai_key_clear_btn', '清除密钥', 'Clear Key');
addSetStr('ai_key_saved_toast', 'API Key 已安全更新', 'API key saved securely');
addSetStr('ai_key_cleared_toast', '已清除该配置档的 API Key', 'Cleared API key for this profile');
addSetStr('ai_key_empty_hint', '请先在草稿框输入或粘贴有效 API Key', 'Enter or paste an API key before saving');
addSetStr('ai_settings_key_invalid_chars', '密钥包含空格或换行等非法控制字符，请检查后重试。', 'API key contains whitespace or control characters. Please check and retry.');
addSetStr('ai_key_storage_title', '硬件加密持久化存储密钥', 'Encrypt & Persist API Key on Device');
addSetStr('ai_key_storage_sub_encrypted', '使用 @kit.AssetStoreKit 与 HUKS 硬件加密保存，重启不丢失', 'Saved via AssetStoreKit & HUKS; persists across app restarts');
addSetStr('ai_key_storage_sub_memory', '仅内存态：不写入持久化存储，退出应用后自动销毁', 'Memory-only: active for current run only, never written to disk');
addSetStr('ai_key_policy_encrypted_badge', '硬件加密持久化', 'Encrypted Store');
addSetStr('ai_key_policy_memory_badge', '仅内存态', 'Memory Only');
addSetStr('ai_key_show', '显示', 'Show');
addSetStr('ai_key_hide', '隐藏', 'Hide');
addSetStr('ai_key_pasted_toast', '已从剪贴板粘贴到草稿框', 'Pasted from clipboard');
addSetStr('ai_key_paste_empty', '剪贴板为空或未包含文本', 'Clipboard is empty');
addSetStr('ai_mismatch_bailian_coding', '检测到阿里云百炼 Coding Key (sk-sp-...)，但当前端点是标准兼容地址，可能导致鉴权失败。', 'Bailian Coding key (sk-sp-...) detected with standard DashScope endpoint.');
addSetStr('ai_mismatch_bailian_std', '检测到标准百炼 Key，但当前端点是 Coding 套餐专用域名，可能无法正常调用。', 'Standard Bailian key detected with Coding Plan endpoint.');
addSetStr('ai_mismatch_groq', '检测到 Groq Key (gsk_...)，但当前端点非 Groq 接口，请核对服务商端点。', 'Groq key (gsk_...) detected with a non-Groq endpoint.');
addSetStr('ai_mismatch_fix_btn', '一键切换推荐端点', 'Switch to Recommended Endpoint');

addSetStr('ai_model_placeholder', '例如：glm-4.5-flash / deepseek-chat / gpt-4o-mini', 'e.g. glm-4.5-flash / deepseek-chat / gpt-4o-mini');
addSetStr('ai_model_pick_btn', '选择模型 ({0})', 'Pick Model ({0})');
addSetStr('ai_model_pick_plain', '选择模型', 'Pick Model');
addSetStr('ai_model_picker_title', '选择对话模型 ({0})', 'Select Chat Model ({0})');
addSetStr('ai_speech_model_picker_title', '选择语音转写模型', 'Select Speech Model');
addSetStr('ai_model_custom_use', '使用自定义输入：{0}', 'Use custom model: {0}');
addSetStr('ai_model_auto_fetch_idle', '修改端点或协议后 750ms 将自动静默拉取可用模型', 'Auto-fetches available models 750ms after endpoint/protocol changes');
addSetStr('ai_model_auto_fetching', '正在同步可用模型列表…', 'Syncing available models…');
addSetStr('ai_model_fetched_count', '已同步 {0} 个模型', 'Synced {0} model(s)');
addSetStr('ai_model_filtered_note', '（已过滤 {0} 个非对话模型）', ' ({0} non-chat filtered)');
addSetStr('ai_cap_vision_yes', '支持视觉', 'Vision');
addSetStr('ai_cap_vision_no', '纯文本', 'Text Only');
addSetStr('ai_cap_reasoning_yes', '支持推理', 'Reasoning');
addSetStr('ai_cap_reasoning_no', '标准直出', 'Direct');
addSetStr('ai_cap_unknown', '能力未知', 'Unknown Caps');
addSetStr('ai_badge_server', '服务端返回', 'Server');
addSetStr('ai_badge_recommended', '推荐', 'Recommended');
addSetStr('ai_badge_current', '当前', 'Current');

addSetStr('ai_probe_btn', '测试对话连通性', 'Test Chat Connection');
addSetStr('ai_speech_probe_btn', '测试语音转写连通性', 'Test Speech Connection');
addSetStr('ai_probing', '正在探测接口连通性…', 'Probing connectivity…');
addSetStr('ai_probe_ok_fmt', '连通成功 · HTTP {0} · {1}ms', 'Connected · HTTP {0} · {1}ms');
addSetStr('ai_probe_fail_fmt', '连通失败：{0}', 'Probe failed: {0}');
addSetStr('ai_probe_unconfigured', '请先填写有效的端点地址与模型名称', 'Configure endpoint URL and model first');
addSetStr('ai_probe_detected_dialect', '识别协议：{0}', 'Detected: {0}');

addSetStr('ai_reasoning_label', '推理思考强度', 'Reasoning Effort');
addSetStr('ai_reasoning_picker_title', '选择推理思考强度', 'Select Reasoning Effort');
addSetStr('ai_reasoning_default', '跟随模型默认', 'Model Default');
addSetStr('ai_reasoning_low', '轻量思考 (Low)', 'Low');
addSetStr('ai_reasoning_medium', '均衡思考 (Medium)', 'Medium');
addSetStr('ai_reasoning_high', '深度思考 (High)', 'High');
addSetStr('ai_reasoning_xhigh', '极限深度 (XHigh)', 'Extra High');
addSetStr('ai_system_prompt_label', '默认系统提示词 (System Prompt)', 'Default System Prompt');
addSetStr('ai_system_prompt_placeholder', '可选：自定义回答风格、角色定位或输出格式', 'Optional: custom persona, rules, or reply format');
addSetStr('ai_adv_toggle_title', '高级模型与运行参数', 'Advanced Model & Runtime Parameters');
addSetStr('ai_adv_toggle_sub', '随机性温度、上下文条数、历史保存、请求头与超时控制', 'Temperature, context turns, history persistence, headers & timeouts');
addSetStr('ai_temperature_label', '生成随机性 (Temperature): {0}', 'Temperature: {0}');
addSetStr('ai_context_msgs_label', '最大上下文消息数: {0} 条', 'Max Context Messages: {0}');
addSetStr('ai_persist_history_title', '保留多轮 AI 对话历史', 'Persist AI Conversation History');
addSetStr('ai_persist_history_sub', '关闭后仅在当前运行会话保留上下文，重启后自动清空', 'When off, conversation turns stay only for the active session');
addSetStr('ai_custom_headers_label', '自定义 HTTP 请求头 (Key: Value 或 JSON)', 'Custom HTTP Headers (Key: Value or JSON)');
addSetStr('ai_custom_headers_placeholder', '每行一组 X-Custom-Header: value，或标准 JSON 对象', 'One X-Header: value per line, or a JSON object');
addSetStr('ai_custom_headers_invalid', '存在无效或保留字段请求头：{0}', 'Invalid or reserved header(s): {0}');
addSetStr('ai_connect_timeout_label', '连接超时 (ms)', 'Connect Timeout (ms)');
addSetStr('ai_idle_timeout_label', '读取 / 空闲超时 (ms)', 'Read / Idle Timeout (ms)');
addSetStr('ai_settings_timeout_connect_s', '连接超时（秒，1~120）', 'Connect timeout (s, 1-120)');
addSetStr('ai_settings_timeout_idle_s', '空闲读取超时（秒，5~600）', 'Idle timeout (s, 5-600)');
addSetStr('ai_timeouts_hint', '连接超时：1–120 秒（默认 10 秒） · 空闲超时：5–600 秒（对话默认 30 秒 / 语音默认 60 秒）', 'Connect: 1-120s (default 10s) · Idle: 5-600s (default 30s Chat / 60s Speech)');
addSetStr('ai_adv_reset_btn', '恢复默认高级参数', 'Reset Advanced Defaults');
addSetStr('ai_settings_reset_defaults', '恢复默认', 'Reset Defaults');
addSetStr('ai_adv_reset_toast', '已恢复高级参数默认值', 'Advanced parameters reset to defaults');

addSetStr('ai_settings_voice_mode_title', 'Copilot 语音输入模式', 'Copilot Voice Input Mode');
addSetStr('ai_settings_voice_mode_sub', '控制 Copilot 语音听写优先使用端侧系统离线识别还是云端转写', 'Choose whether Copilot dictation uses on-device system speech or cloud transcription');
addSetStr('ai_settings_voice_mode_auto', '自动（优先云端流式/分段）', 'Auto (Cloud Streaming First)');
addSetStr('ai_settings_voice_mode_system', '仅端侧系统离线识别', 'System Offline Only');
addSetStr('ai_settings_voice_mode_cloud', '仅云端模型识别', 'Cloud ASR Only');
addSetStr('ai_settings_sys_speech_ready', '端侧中文离线识别可用', 'System Offline ASR Ready');
addSetStr('ai_settings_sys_speech_unavailable', '端侧离线识别不可用', 'System Offline ASR Unavailable');
addSetStr('ai_speech_system_inactive_note', '当前 Copilot 语音输入设为「仅端侧系统离线识别」，云端连接测试已禁用；切换为「自动」或「仅云端」后下方配置生效。', 'Cloud ASR settings below apply when Voice Input Mode is Auto or Cloud; cloud probe is disabled in System-only mode.');
addSetStr('ai_speech_inherited_unset', '当前活跃对话配置尚未设置服务地址', 'Active chat profile endpoint is not configured yet');
addSetStr('ai_speech_inherited_key_ok', 'API 密钥：复用当前对话配置密钥', 'API key: Inherited from active chat profile');
addSetStr('ai_speech_inherited_key_loopback', 'API 密钥：本地回环地址无需密钥', 'API key: Not required for local loopback');
addSetStr('ai_speech_inherited_key_missing', 'API 密钥：当前对话配置尚未保存密钥', 'API key: Not saved on active chat profile');
addSetStr('ai_speech_model_auto_placeholder', '自动（默认：{0}）', 'Auto (default: {0})');
addSetStr('ai_speech_picker_auto_title', '自动（跟随端点默认：{0}）', 'Auto (follow endpoint default: {0})');
addSetStr('ai_speech_picker_auto_sub', '留空模型字段，按当前服务地址自动选择默认转写模型', 'Leave blank to infer default ASR model from endpoint');
addSetStr('ai_speech_fetch_empty_hint', '服务端未返回专用语音模型，可从推荐列表选择或手动输入', 'No dedicated speech models returned by server; pick from recommended list or enter manually');
addSetStr('speech_model_tts_unsupported', '该模型为语音合成 (TTS) 模型，不支持语音转文字识别。', 'This model is a Text-to-Speech (TTS) model and does not support speech recognition.');
addSetStr('speech_model_async_filetrans_unsupported', '该模型为异步文件转写模型，不支持实时麦克风与流式听写。', 'This model is an async file-transcription model and does not support real-time dictation.');

addSetStr('ai_speech_source_label', '云端转写配置来源', 'Cloud Speech Config Source');
addSetStr('ai_speech_source_follow', '复用对话配置', 'Follow Chat');
addSetStr('ai_speech_source_custom', '独立语音配置', 'Custom Speech');
addSetStr('ai_speech_follow_card_title', '当前正复用对话配置档的接口与密钥', 'Inheriting Active Chat Profile Endpoint & Key');
addSetStr('ai_speech_follow_model_hint', '将默认使用转写模型：{0}', 'Default ASR model: {0}');
addSetStr('ai_speech_same_origin_warn', '独立语音端点与对话端点同源，若无需隔离密钥可直接切换为「复用对话配置」。', 'Custom speech endpoint shares the same origin as chat; consider Follow Chat.');
addSetStr('ai_speech_model_label', '语音转写模型', 'Speech Transcription Model');
addSetStr('ai_speech_lang_label', '识别语种代码', 'Recognition Language');
addSetStr('ai_speech_lang_auto', '自动检测', 'Auto');
addSetStr('ai_speech_lang_zh', '中文', '中文');
addSetStr('ai_speech_lang_en', 'English', 'English');
addSetStr('ai_speech_lang_ja', '日本語', '日本語');
addSetStr('ai_speech_lang_ko', '한국어', '한국어');
addSetStr('ai_speech_adv_toggle_title', '高级语音识别与 VAD 参数', 'Advanced ASR & VAD Parameters');
addSetStr('ai_speech_adv_toggle_sub', '识别语种、领域热词 Prompt、VAD 自动分段与请求超时', 'Language, hotwords prompt, VAD segmentation & timeouts');
addSetStr('ai_speech_prompt_label', '转写热词与领域提示 (Prompt)', 'Transcription Hotwords / Prompt');
addSetStr('ai_speech_prompt_placeholder', '可选：填入会议专有名词、人名或技术缩写以提升识别率', 'Optional domain terms, names, or technical acronyms');
addSetStr('ai_vad_switch_title', 'VAD 语音端点自动检测与分段', 'VAD Auto Voice Segmentation');
addSetStr('ai_vad_switch_sub', '自动识别说话停顿并实时提交转写分段，降低字幕延迟', 'Automatically segments speech on pauses for lower latency');
addSetStr('ai_vad_threshold_label', '人声触发阈值: {0} dB', 'Voice Trigger Threshold: {0} dB');
addSetStr('ai_vad_silence_label', '静音提交延迟: {0} ms', 'Silence Commit Delay: {0} ms');

addSetStr('ai_chat_mode_label', '默认 Copilot 对话模式', 'Default Copilot Mode');
addSetStr('ai_chat_mode_agent', 'Agent 智能代理', 'Agent Mode');
addSetStr('ai_chat_mode_ask', 'Ask 纯问答模式', 'Ask Mode');
addSetStr('ai_caption_display_label', '字幕显示模式', 'Caption Display Mode');
addSetStr('ai_caption_bilingual', '双语对照', 'Bilingual');
addSetStr('ai_caption_translated', '仅译文', 'Translated Only');
addSetStr('ai_caption_original', '仅原文', 'Original Only');
addSetStr('ai_translation_mode_label', '同传翻译工作模式', 'Translation Working Mode');
addSetStr('ai_translation_mode_room', '优先房间字幕代理', 'Room Agent Preferred');
addSetStr('ai_translation_mode_local', '仅本机实时翻译', 'Local Translation Only');
addSetStr('ai_settings_prefer_room_agent', '优先使用共享房间字幕代理', 'Prefer Shared Room Caption Agent');
addSetStr('ai_settings_prefer_room_agent_desc', '房间代理在线时，会中字幕与翻译优先由代理协调，减少重复消耗与竞争。', 'When a room agent is active, coordinate captions and translation through it first.');
addSetStr('ai_translation_local_mic_title', '同传包含本地麦克风发言', 'Include Local Mic in Translation');
addSetStr('ai_translation_local_mic_sub', '启用后自己的发言也会同步翻译为目标语种', 'Translate your own spoken audio into target language as well');
addSetStr('ai_translation_adv_toggle_title', '高级独立翻译配置', 'Advanced Translation Override');
addSetStr('ai_translation_adv_toggle_sub', '可为实时同传单独指定配置档、轻量化模型或专用提示词', 'Optional separate profile, fast model, or custom translation prompt');
addSetStr('ai_translation_profile_label', '翻译专用配置档', 'Translation Profile');
addSetStr('ai_translation_profile_picker_title', '选择翻译专用配置档', 'Select Translation Profile');
addSetStr('ai_translation_follow_chat', '跟随当前对话配置档', 'Follow Active Chat Profile');
addSetStr('ai_translation_model_override_label', '翻译模型覆盖（留空则继承配置档模型）', 'Translation Model Override (blank = inherit)');
addSetStr('ai_translation_model_inherit', '继承配置档模型', 'Use profile model');
addSetStr('ai_translation_suggested_label', '推荐模型（复用已拉取聊天模型或默认）', 'Suggested Models (fetched or default)');
addSetStr('ai_translation_prompt_label', '自定义翻译系统提示词', 'Custom Translation System Prompt');
addSetStr('ai_translation_prompt_placeholder', '可选：例如「保留英文技术术语，采用简洁商务口译风格」', 'Optional style or terminology prompt for translation');
addSetStr('ai_permissions_section', '智能操作与账号权限控制', 'Action Confirmations & Permissions');
addSetStr('ai_settings_info_dialog_close', '知道了', 'Got It');
addSetStr('ai_info_protocol_title', '对话协议、模型能力与安全边界', 'Protocol, Capabilities & Privacy Boundary');
addSetStr('ai_info_protocol_body', '1. 支持 OpenAI Chat/Responses、Anthropic Messages 与 Gemini SSE 流式协议。\n2. 密钥按服务端与账号维度隔离存储在硬件加密库或仅驻留内存。\n3. 端到端加密会议默认禁止 AI 访问会中上下文，需在本场会议手动临时授权。', '1. Supports OpenAI Chat/Responses, Anthropic Messages, and Gemini SSE streaming.\n2. Secrets are isolated per server and account in hardware encrypted storage or memory only.\n3. E2EE meetings block AI context and tool access until explicitly authorized.');
addSetStr('ai_info_speech_title', '语音转写协议与多模式说明', 'Speech Transcription & Voice Input');
addSetStr('ai_info_speech_body', '1. 支持 OpenAI /audio/transcriptions、Chat InputAudio 以及阿里云百炼 Qwen/Paraformer WebSocket 实时流式识别。\n2. 复用对话配置模式下仍可单独覆盖语音识别模型。\n3. 会中开启端到端加密时自动阻断云端语音上传。', '1. Supports OpenAI multipart, Chat InputAudio, and DashScope WebSocket realtime ASR.\n2. Follow-Chat mode still allows choosing a separate speech model.\n3. Cloud voice upload is blocked automatically when meeting E2EE is enabled.');
addSetStr('ai_info_tools_title', 'AI 智能体工具授权说明', 'Agent Tool Permissions');
addSetStr('ai_info_tools_body', '查询日程、与会人员与媒体设备等只读工具可由 Agent 自动调用；新建日程、主持人踢人/全员静音、变更客户端配置与通讯录写操作必须经过您的明确点击确认才会执行。', 'Read-only queries run automatically; write actions such as scheduling, host moderation, settings changes, and contact updates require explicit confirmation.');
addSetStr('ai_info_voice_title', '语音听写与会中音频旁路', 'Voice Dictation & Meeting Audio Tap');
addSetStr('ai_info_voice_body', '非会中使用独立麦克风采音；会中开启麦克风时，自动模式或云端模式会直接旁路复用现有会议音频流，避免抢占麦克风设备。', 'Uses a dedicated recorder outside meetings; inside an active mic meeting, Auto/Cloud mode taps the existing mic stream without hardware contention.');
addSetStr('ai_info_captions_title', '会中实时字幕与翻译架构', 'Live Captions & Room Translation');
addSetStr('ai_info_captions_body', '支持双语并列、仅看译文与仅看原文三种展示；当网络或鉴权连续失败时，会触发安全降级并保留原始语音字幕。', 'Supports Bilingual, Translated-only, and Original-only views. Repeated network or auth failures degrade gracefully while preserving original captions.');
addSetStr('ai_clear_history_btn', '清除当前账号 AI 对话历史', 'Clear Account AI Chat History');
addSetStr('ai_clear_history_title', '清除 AI 对话历史？', 'Clear AI Chat History?');
addSetStr('ai_clear_history_desc', '将清空当前账号保存在本地的所有 AI 助手会话记录，服务商配置与密钥不受影响。', 'Clears locally saved AI assistant conversations for this account. Profiles and keys remain intact.');
addSetStr('ai_clear_history_done', '已清除当前账号 AI 对话历史', 'Cleared saved AI chat history');
addSetStr('ai_clear_history_failed', '未能清除全部 AI 对话历史，请重试。', 'Could not clear all saved AI chat history. Please retry.');

addSetStr('search_ai_profiles_title', 'AI 多配置档管理', 'AI Configuration Profiles');
addSetStr('search_ai_profiles_sub', '切换、新建、复制或删除独立的模型服务商配置档', 'Switch, create, duplicate, or delete isolated provider profiles');
addSetStr('search_ai_preset_title', 'AI 服务商一键预设', 'AI Provider Presets');
addSetStr('search_ai_preset_sub', '内置智谱、DeepSeek、百炼、硅基流动、OpenAI、Claude、Gemini', 'Zhipu, DeepSeek, Bailian, SiliconFlow, OpenAI, Claude, Gemini');
addSetStr('search_ai_protocol_title', 'AI 协议兼容格式', 'AI Protocol Dialect');
addSetStr('search_ai_protocol_sub', 'OpenAI Chat / Responses / Anthropic Messages / Gemini', 'OpenAI Chat / Responses / Anthropic Messages / Gemini');
addSetStr('search_ai_endpoint_title', 'AI 对话接口地址', 'AI Chat Endpoint URL');
addSetStr('search_ai_endpoint_sub', '支持标准 HTTPS 服务商与本机回环 Ollama 地址', 'Supports HTTPS providers and local loopback Ollama URLs');
addSetStr('search_ai_key_title', 'API Key 密钥编辑', 'API Key Editor');
addSetStr('search_ai_key_sub', '非回填草稿框编辑、剪贴板粘贴、显隐切换与一键清除', 'Non-prefilled draft editor, paste button, toggle, and clear');
addSetStr('search_ai_key_storage_title', 'API Key 存储策略', 'API Key Storage Policy');
addSetStr('search_ai_key_storage_sub', '切换硬件加密库 (AssetStore/HUKS) 持久化或仅内存态', 'Encrypted persistent store (AssetStore/HUKS) or memory-only');
addSetStr('search_ai_model_title', '对话模型选择与能力识别', 'Chat Model & Capability Badges');
addSetStr('search_ai_model_sub', '750ms 防抖自动静音拉取模型，展示 Vision / Reasoning 徽章', '750ms auto-fetch model catalog with Vision & Reasoning badges');
addSetStr('search_ai_probe_title', '对话连通性探测', 'Chat Connectivity Probe');
addSetStr('search_ai_probe_sub', '一键测试当前对话端点、模型与密钥延迟', 'Verify active chat endpoint, model, and key latency');
addSetStr('search_ai_reasoning_title', '推理思考强度', 'Reasoning Effort');
addSetStr('search_ai_reasoning_sub', '配置默认 / Low / Medium / High / XHigh 推理等级', 'Configure Default / Low / Medium / High / XHigh reasoning');
addSetStr('search_ai_prompt_title', 'AI 默认系统提示词', 'Default System Prompt');
addSetStr('search_ai_prompt_sub', '自定义 AI Copilot 回答风格、角色定位与规则', 'Customize AI Copilot persona, reply style, and rules');
addSetStr('search_ai_adv_title', '高级模型与运行参数', 'Advanced Model Parameters');
addSetStr('search_ai_adv_sub', '调节 Temperature 随机性或恢复高级参数默认值', 'Tune Temperature randomness or reset advanced defaults');
addSetStr('search_ai_ctx_title', '上下文条数与对话历史保留', 'Context Window & History Persistence');
addSetStr('search_ai_ctx_sub', '限制单轮携带消息条数并控制是否持久化聊天历史', 'Configure max context turns and local history persistence');
addSetStr('search_ai_headers_title', '自定义 HTTP 请求头', 'Custom HTTP Headers');
addSetStr('search_ai_headers_sub', '配置网关认证或定制路由所需的额外请求头', 'Extra Key: Value or JSON headers for API gateways');
addSetStr('search_ai_timeouts_title', 'AI 连接与读取超时', 'Connect & Idle Timeouts');
addSetStr('search_ai_timeouts_sub', '调整 AI 模型拉取及流式生成的连接/空闲超时（1~120 秒 / 5~600 秒）', 'Adjust connect (1-120s) and streaming idle (5-600s) timeouts');
addSetStr('search_ai_clear_history_title', '清除已保存的 AI 对话历史', 'Clear Saved AI History');
addSetStr('search_ai_clear_history_sub', '删除本机持久化存储的所有 AI 助手会话记录', 'Delete locally persisted AI assistant conversation sessions');
addSetStr('search_ai_speech_lang_title', '语音识别语种与热词提示词', 'Speech Recognition Language & Prompt');
addSetStr('search_ai_speech_lang_sub', '设置 ASR 识别语种代码（auto/zh/en/ja/ko）与专业术语提示词', 'Set ASR recognition language tag and domain hotword prompt');
addSetStr('search_ai_trans_config_title', '实时翻译语言与字幕风格', 'Live Translation Language & Style');
addSetStr('search_ai_trans_config_sub', '配置双语/译文/原文显示、目标语种（zh/en/ja/ko）与本端麦克风翻译', 'Configure caption display style, target language, and local microphone translation');
addSetStr('search_ai_voice_title', '语音输入与转写引擎', 'Voice Input & ASR Engine');
addSetStr('search_ai_voice_sub', '切换端侧离线多路、系统 CoreSpeechKit 或云端转写', 'Offline multi-speaker, CoreSpeechKit, or cloud transcription');
addSetStr('search_ai_speech_source_title', '语音配置来源与服务商预设', 'Speech Config Source & Presets');
addSetStr('search_ai_speech_source_sub', '复用对话配置或独立选择智谱 ASR / SenseVoice / Groq Whisper', 'Follow chat or pick Zhipu ASR, SenseVoice, Groq, OpenAI');
addSetStr('search_ai_speech_ep_title', '语音转写端点、密钥与模型', 'Speech Endpoint, Key & Model');
addSetStr('search_ai_speech_ep_sub', '配置独立语音转写接口地址、密钥与 Whisper/ASR 模型', 'Configure custom speech URL, secret key, and ASR model');
addSetStr('search_ai_speech_probe_title', '语音转写连通性探测', 'Speech Connectivity Probe');
addSetStr('search_ai_speech_probe_sub', '测试当前语音转写服务商连通性与可用性', 'Test active speech transcription provider connectivity');
addSetStr('search_ai_vad_title', 'VAD 语音检测与自动分段', 'VAD Auto Voice Segmentation');
addSetStr('search_ai_vad_sub', '开关自动分段并调节人声触发分贝阈值与静音延迟', 'Auto segmentation with dB trigger threshold and silence delay');
addSetStr('search_ai_speech_adv_title', '识别语种与转写热词提示', 'ASR Language & Hotwords Prompt');
addSetStr('search_ai_speech_adv_sub', '预设识别语种代码或添加会议专有热词提升准确率', 'Configure language code and domain hotwords prompt');
addSetStr('search_ai_chat_mode_title', '默认 Copilot 对话模式', 'Default Copilot Mode');
addSetStr('search_ai_chat_mode_sub', '在 Agent 智能代理与 Ask 纯问答模式间切换', 'Switch between Agent action mode and Ask Q&A mode');
addSetStr('search_ai_captions_title', '自动字幕与字幕显示模式', 'Auto Captions & Display Mode');
addSetStr('search_ai_captions_sub', '入会自动开启字幕及双语对照 / 仅译文 / 仅原文布局', 'Auto captions on join and Bilingual / Translated / Original');
addSetStr('search_ai_translate_title', '同传翻译与目标语种', 'Live Translation & Target Language');
addSetStr('search_ai_translate_sub', '启用实时翻译并设定目标翻译语言（如 en / zh-CN / ja）', 'Enable live translation and target language code');
addSetStr('search_ai_trans_mode_title', '同传模式与本地麦克风收录', 'Translation Mode & Local Mic');
addSetStr('search_ai_trans_mode_sub', '选择房间字幕代理或本机翻译，决定是否翻译自己发言', 'Room Agent vs Local Only, plus local mic translation');
addSetStr('search_ai_trans_adv_title', '高级独立翻译配置', 'Advanced Translation Override');
addSetStr('search_ai_trans_adv_sub', '指定翻译专用配置档、轻量化覆盖模型与译文提示词', 'Separate translation profile, model override, and system prompt');
addSetStr('search_ai_minutes_title', '会后纪要与清除 AI 历史', 'Auto Minutes & Clear AI History');
addSetStr('search_ai_minutes_sub', '退会自动总结纪要，或一键清除当前账号保存的对话记录', 'Auto minutes on leave and one-tap account chat history clear');
addSetStr('search_ai_actions_title', 'AI 智能操作执行确认', 'Copilot Meeting Actions');
addSetStr('search_ai_actions_sub', '控制 AI Copilot 是否可执行静音、镜头等会中控制动作', 'Allow Copilot to execute confirmed meeting controls');
addSetStr('search_ai_account_tools_title', 'AI 账号日程与通讯录权限', 'Copilot Schedule & Contacts Tools');
addSetStr('search_ai_account_tools_sub', '授权 AI 读取或检索当前账号的日程安排与联系人工具', 'Allow Copilot access to schedule and directory tools');

addSetStr('fx_section_title', 'AI 降噪、插件与媒体管线', 'AI Denoise, Plugins & Media Effects');
addSetStr('fx_denoise_group', '音频降噪引擎', 'Audio Denoise Engine');
addSetStr('fx_mode_off_title', '关闭 AI 降噪', 'AI Denoise Off');
addSetStr('fx_mode_off_sub', '使用平台默认 3A 语音前处理', 'Use platform default 3A audio preprocessing');
addSetStr('fx_mode_rnnoise_title', 'RNNoise 轻量降噪', 'RNNoise Lightweight');
addSetStr('fx_mode_rnnoise_sub', '低功耗实时人声稳态降噪', 'Low-power real-time stationary noise suppression');
addSetStr('fx_mode_gtcrn_title', 'GTCRN 深度 AI 降噪', 'GTCRN Deep AI Denoise');
addSetStr('fx_mode_gtcrn_sub', '推荐：抑制键盘、风噪与突发性背景噪声', 'Recommended: suppresses keyboard, wind & transient noise');
addSetStr('fx_mode_plugin_title', '外部音频插件', 'External Audio Plugin');
addSetStr('fx_mode_plugin_sub', '使用已导入的签名 C-ABI 降噪插件', 'Use imported signed C-ABI denoise plugin');
addSetStr('fx_hw3a_prefix', '硬件 3A 协同策略：', 'Hardware 3A Strategy: ');
addSetStr('fx_hw3a_keep_aec', '保留平台 AEC', 'Keep Platform AEC');
addSetStr('fx_hw3a_disable_os_ns', '关闭系统 NS 防双压', 'Disable OS NS (avoid double NS)');
addSetStr('fx_hw3a_keep_os_ns', '保留系统 NS', 'Keep OS NS');
addSetStr('fx_hw3a_keep_agc', '保留平台 AGC', 'Keep Platform AGC');
addSetStr('fx_plugin_catalog_title', '插件目录 (.chvpack)', 'Plugin Catalog (.chvpack)');
addSetStr('fx_import_chvpack_btn', '+ 导入 .chvpack', '+ Import .chvpack');
addSetStr('fx_refresh_catalog_btn', '刷新', 'Refresh');
addSetStr('fx_last_imported_prefix', '最近导入：', 'Last imported: ');
addSetStr('fx_e2ee_blocked_prefix', 'E2EE 已阻断未签名插件：', 'Blocked in E2EE room: ');
addSetStr('fx_plugins_empty_hint', '暂无已加载的外部插件，内置管线稳定运行中。', 'No external plugins loaded; built-in pipeline active.');
addSetStr('fx_badge_builtin', '内置', 'Built-in');
addSetStr('fx_badge_signed', 'Ed25519 已签名', 'Ed25519 Signed');
addSetStr('fx_badge_unsigned', '未签名', 'Unsigned');
addSetStr('fx_badge_e2ee_blocked', 'E2EE 已阻断', 'E2EE Blocked');
addSetStr('fx_badge_active', '已启用', 'Active');
addSetStr('fx_activate_btn', '启用', 'Enable');
addSetStr('fx_deactivate_btn', '停用', 'Disable');
addSetStr('fx_diag_group_title', '音频上行管线实时诊断', 'Audio Uplink Diagnostics');
addSetStr('fx_refresh_diag_btn', '刷新诊断', 'Refresh');
addSetStr('fx_diag_no_audio', '当前未进入会议音轨；加入会议后将展示真实帧耗时与后端指标。', 'Not in active audio uplink yet; join a meeting for live metrics.');
addSetStr('fx_diag_backend', '降噪后端', 'NS Backend');
addSetStr('fx_diag_frames', '处理 / 旁路 / 失败', 'Frames (OK / Bypass / Fail)');
addSetStr('fx_diag_lock_wait', '锁等待 (P50/P99/Max)', 'Lock Wait (P50/P99/Max)');
addSetStr('fx_diag_frame_time', '帧耗时 (P50/P99/Max)', 'Frame Time (P50/P99/Max)');
addSetStr('fx_diag_aux_sink', '辅助槽位 (P50/P99/Max)', 'Aux Sink (P50/P99/Max)');
addSetStr('fx_diag_plugin_errors', '插件异常计数', 'Plugin Errors');
addSetStr('fx_diag_faulted', '已熔断旁路', 'Faulted Bypass');
addSetStr('fx_diag_healthy', '运行正常', 'Healthy');
addSetStr('fx_video_summary_title', '视频特效管线状态', 'Video Effects Pipeline');
addSetStr('fx_video_bound', 'C++ 特效运行时已就绪', 'Native Effects Runtime Bound');
addSetStr('fx_video_unbound', '尚未绑定运行时', 'Runtime Unbound');
addSetStr('fx_video_src_attached', '已挂载相机源', 'Camera Source Attached');
addSetStr('fx_video_src_detached', '未挂载相机源', 'No Camera Source');
addSetStr('fx_import_failed', '导入 .chvpack 模型包失败', 'Failed to import .chvpack package');

export class SettingsStrings {
  public static tr(key: string, langCode: string = AppStrings.currentLanguageCode()): string {
    if (key.startsWith('settings_ws_')) {
      return AppStrings.getForLang(key, langCode);
    }
    return AppStrings.getFromModule('settings', key, SETTINGS_ZH, SETTINGS_EN, langCode);
  }

  public static fmt(
    key: string,
    langCode: string,
    ...args: Array<string | number>
  ): string {
    let text: string = SettingsStrings.tr(key, langCode);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }

  public static mediaEffectsSettingsStrings(
    langCode: string = AppStrings.currentLanguageCode()
  ): MediaEffectsSettingsStrings {
    return {
      sectionTitle: SettingsStrings.tr('fx_section_title', langCode),
      denoiseGroupTitle: SettingsStrings.tr('fx_denoise_group', langCode),
      modeOffTitle: SettingsStrings.tr('fx_mode_off_title', langCode),
      modeOffSub: SettingsStrings.tr('fx_mode_off_sub', langCode),
      modeRnnoiseTitle: SettingsStrings.tr('fx_mode_rnnoise_title', langCode),
      modeRnnoiseSub: SettingsStrings.tr('fx_mode_rnnoise_sub', langCode),
      modeGtcrnTitle: SettingsStrings.tr('fx_mode_gtcrn_title', langCode),
      modeGtcrnSub: SettingsStrings.tr('fx_mode_gtcrn_sub', langCode),
      modePluginTitle: SettingsStrings.tr('fx_mode_plugin_title', langCode),
      modePluginSub: SettingsStrings.tr('fx_mode_plugin_sub', langCode),
      hw3aSummaryPrefix: SettingsStrings.tr('fx_hw3a_prefix', langCode),
      hw3aKeepAec: SettingsStrings.tr('fx_hw3a_keep_aec', langCode),
      hw3aDisableOsNs: SettingsStrings.tr('fx_hw3a_disable_os_ns', langCode),
      hw3aKeepOsNs: SettingsStrings.tr('fx_hw3a_keep_os_ns', langCode),
      hw3aKeepAgc: SettingsStrings.tr('fx_hw3a_keep_agc', langCode),
      pluginCatalogTitle: SettingsStrings.tr('fx_plugin_catalog_title', langCode),
      importChvpackBtn: SettingsStrings.tr('fx_import_chvpack_btn', langCode),
      refreshCatalogBtn: SettingsStrings.tr('fx_refresh_catalog_btn', langCode),
      lastImportedPrefix: SettingsStrings.tr('fx_last_imported_prefix', langCode),
      e2eeBlockedBannerPrefix: SettingsStrings.tr('fx_e2ee_blocked_prefix', langCode),
      pluginsEmptyHint: SettingsStrings.tr('fx_plugins_empty_hint', langCode),
      badgeBuiltin: SettingsStrings.tr('fx_badge_builtin', langCode),
      badgeSigned: SettingsStrings.tr('fx_badge_signed', langCode),
      badgeUnsigned: SettingsStrings.tr('fx_badge_unsigned', langCode),
      badgeE2eeBlocked: SettingsStrings.tr('fx_badge_e2ee_blocked', langCode),
      badgeActive: SettingsStrings.tr('fx_badge_active', langCode),
      activateBtn: SettingsStrings.tr('fx_activate_btn', langCode),
      deactivateBtn: SettingsStrings.tr('fx_deactivate_btn', langCode),
      diagGroupTitle: SettingsStrings.tr('fx_diag_group_title', langCode),
      refreshDiagBtn: SettingsStrings.tr('fx_refresh_diag_btn', langCode),
      diagNoAudioBound: SettingsStrings.tr('fx_diag_no_audio', langCode),
      diagBackendLabel: SettingsStrings.tr('fx_diag_backend', langCode),
      diagFramesLabel: SettingsStrings.tr('fx_diag_frames', langCode),
      diagLockWaitLabel: SettingsStrings.tr('fx_diag_lock_wait', langCode),
      diagFrameTimeLabel: SettingsStrings.tr('fx_diag_frame_time', langCode),
      diagAuxSinkLabel: SettingsStrings.tr('fx_diag_aux_sink', langCode),
      diagPluginErrorsLabel: SettingsStrings.tr('fx_diag_plugin_errors', langCode),
      diagFaultedBadge: SettingsStrings.tr('fx_diag_faulted', langCode),
      diagHealthyBadge: SettingsStrings.tr('fx_diag_healthy', langCode),
      videoSummaryTitle: SettingsStrings.tr('fx_video_summary_title', langCode),
      videoBoundLabel: SettingsStrings.tr('fx_video_bound', langCode),
      videoUnboundLabel: SettingsStrings.tr('fx_video_unbound', langCode),
      videoSourceAttachedLabel: SettingsStrings.tr('fx_video_src_attached', langCode),
      videoSourceDetachedLabel: SettingsStrings.tr('fx_video_src_detached', langCode),
      importFailedMessage: SettingsStrings.tr('fx_import_failed', langCode)
    };
  }
}
