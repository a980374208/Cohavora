// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';
import { SettingsStrings } from './SettingsStrings';
import { AiSettingsSubTab, SettingsPage, SettingsSearchEntry } from './SettingsTypes';

interface SearchEntrySpec {
  id: string;
  titleKey: string;
  subtitleKey: string;
  page: SettingsPage;
  subTabIndex: number;
  tab?: string;
  aiSubTab?: AiSettingsSubTab;
  highlightItemId?: string;
  keywords: Array<string>;
}

const ENTRY_SPECS: Array<SearchEntrySpec> = [
  {
    id: 'workspace_mode',
    titleKey: 'settings_ws_mode_section',
    subtitleKey: 'settings_ws_mode_channel_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    highlightItemId: 'workspace_mode',
    keywords: ['workspace', 'mode', 'channel', 'oopz', 'guild', 'voice', 'meeting', 'restart']
  },
  {
    id: 'profile_account',
    titleKey: 'page_profile',
    subtitleKey: 'profile_minutes_btn',
    page: SettingsPage.Profile,
    subTabIndex: 0,
    keywords: ['profile', 'account', 'user', 'logout', '个人资料', '账号', '退出登录', '纪要']
  },
  {
    id: 'profile_change_password',
    titleKey: 'search_profile_pwd_title',
    subtitleKey: 'search_profile_pwd_sub',
    page: SettingsPage.Profile,
    subTabIndex: 0,
    highlightItemId: 'profile_change_password',
    keywords: ['password', 'login', 'security', 'reset', '修改密码', '登录密码', '密码', '账号安全']
  },
  {
    id: 'appearance_theme',
    titleKey: 'appearance_section',
    subtitleKey: 'appearance_teal',
    page: SettingsPage.General,
    subTabIndex: 0,
    keywords: ['theme', 'appearance', 'obsidian', 'teal', 'light', 'dark', '外观', '主题', '暗夜', '青岚', '亮色']
  },
  {
    id: 'panel_opacity',
    titleKey: 'fx_panel_opacity_label',
    subtitleKey: 'fx_panel_opacity_search_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    highlightItemId: 'panel_opacity',
    keywords: ['opacity', 'panel opacity', 'transparency', 'translucent', 'glass', 'card', '透明度', '不透明度', '面板不透明度', '控件透明度', '空间透明度', '半透明', '毛玻璃', '背景特效']
  },
  {
    id: 'fx_idle_power_save',
    titleKey: 'fx_idle_power_save_title',
    subtitleKey: 'fx_idle_power_save_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    highlightItemId: 'fx_idle_power_save',
    keywords: ['power', 'battery', 'idle', 'fps', 'motion', 'background', '节能', '省电', '静置', '背景静置节能', '持续播放', '流畅', '背景特效']
  },
  {
    id: 'app_language',
    titleKey: 'language_section',
    subtitleKey: 'language_system_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    keywords: ['language', 'locale', 'zh', 'en', 'chinese', 'english', 'system', '语言', '中文', '英文', '跟随系统']
  },
  {
    id: 'network_hud',
    titleKey: 'network_hud_title',
    subtitleKey: 'network_hud_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    keywords: ['network', 'qos', 'latency', 'loss', '网络', '延迟', '丢包', '码率']
  },
  {
    id: 'join_defaults',
    titleKey: 'join_defaults_section',
    subtitleKey: 'auto_mic_sub',
    page: SettingsPage.General,
    subTabIndex: 0,
    keywords: ['mic', 'camera', 'speaker', 'hud', 'join', '入会', '麦克风', '摄像头', '扬声器', '常规']
  },
  {
    id: 'video_preview_quality',
    titleKey: 'camera_preview_title',
    subtitleKey: 'camera_mirror_sub',
    page: SettingsPage.AudioVideo,
    subTabIndex: 0,
    keywords: [
      'camera', 'preview', 'xcomponent', 'mirror', '720p', '1080p', 'quality',
      'beauty', 'effects',
      '摄像头', '预览', '镜像', '清晰度', '分辨率', '美颜', '虚拟背景', '背景虚化', '特效'
    ]
  },
  {
    id: 'video_encoder',
    titleKey: 'video_encoder_section',
    subtitleKey: 'enc_auto',
    page: SettingsPage.AudioVideo,
    subTabIndex: 0,
    keywords: ['encoder', 'codec', 'avcodec', 'ohos_avcodec', 'software', 'auto', 'h264', 'h265', 'hevc', 'vp8', 'vp9', 'av1', '编码', '硬编', '软编', '解码', '视频']
  },
  {
    id: 'video_codec_pref',
    titleKey: 'video_codec_pref_section',
    subtitleKey: 'codec_auto_title',
    page: SettingsPage.AudioVideo,
    subTabIndex: 0,
    keywords: ['h264', 'h.264', 'h265', 'h.265', 'hevc', 'vp8', 'vp9', 'av1', 'codec', 'format', '视频格式', '编码格式', '硬编', '软编']
  },
  {
    id: 'audio_route_test',
    titleKey: 'audio_route_section',
    subtitleKey: 'mic_test_title',
    page: SettingsPage.AudioVideo,
    subTabIndex: 1,
    keywords: ['audio', 'route', 'mic', 'speaker', 'bluetooth', 'earpiece', 'test', '音频', '路由', '麦克风', '扬声器', '试听']
  },
  {
    id: 'local_recorder',
    titleKey: 'recorder_section',
    subtitleKey: 'device_check_btn',
    page: SettingsPage.AudioVideo,
    subTabIndex: 1,
    keywords: ['wav', 'record', 'recorder', 'loopback', 'prejoin', 'dsp', 'aec', 'ns', 'agc', '录制', '录音', '回环', '降噪', '回声消除']
  },
  {
    id: 'share_protection',
    titleKey: 'page_share',
    subtitleKey: 'share_privacy_title',
    page: SettingsPage.ShareProtection,
    subTabIndex: 0,
    keywords: ['share', 'privacy', 'floating', 'clarity', 'audio', 'call', '共享', '隐私', '悬浮条', '防打扰', '清晰']
  },
  {
    id: 'e2ee_security',
    titleKey: 'sec_e2ee_title',
    subtitleKey: 'sec_room_status_title',
    page: SettingsPage.SecurityPrivacy,
    subTabIndex: 0,
    keywords: ['e2ee', 'encrypt', 'fingerprint', 'aes', 'key', 'privacy', 'huks', 'ca', 'tls', '端到端', '加密', '密钥', '证书', '指纹', '安全']
  },
  {
    id: 'security_biometric',
    titleKey: 'search_sec_biometric_title',
    subtitleKey: 'search_sec_biometric_sub',
    page: SettingsPage.SecurityPrivacy,
    subTabIndex: 0,
    highlightItemId: 'security_biometric',
    keywords: ['biometric', 'fingerprint', 'face', 'unlock', 'quick sign-in', '指纹', '面容', '生物识别', '快捷登录', '安全']
  },
  {
    id: 'ai_profiles',
    titleKey: 'search_ai_profiles_title',
    subtitleKey: 'search_ai_profiles_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_profiles',
    keywords: ['ai', 'profile', 'profiles', 'switch', 'duplicate', 'create', 'delete', '配置档', '多配置', '切换', '新建', '复制', '删除']
  },
  {
    id: 'ai_provider_preset',
    titleKey: 'search_ai_preset_title',
    subtitleKey: 'search_ai_preset_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_provider_preset',
    keywords: ['preset', 'provider', 'zhipu', 'glm', 'coding', 'deepseek', 'bailian', 'qwen', 'dashscope', 'siliconflow', 'openai', 'anthropic', 'claude', 'gemini', 'ollama', '预设', '服务商', '智谱', '百炼', '硅基流动']
  },
  {
    id: 'ai_protocol',
    titleKey: 'search_ai_protocol_title',
    subtitleKey: 'search_ai_protocol_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_protocol',
    keywords: ['protocol', 'dialect', 'openai', 'responses', 'anthropic', 'messages', 'gemini', 'sse', '协议', '兼容格式', '对话协议']
  },
  {
    id: 'ai_endpoint',
    titleKey: 'search_ai_endpoint_title',
    subtitleKey: 'search_ai_endpoint_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_endpoint',
    keywords: ['endpoint', 'url', 'api', 'base url', 'https', 'localhost', '127.0.0.1', 'ollama', '接口', '地址', '端点', '回环']
  },
  {
    id: 'ai_api_key',
    titleKey: 'search_ai_key_title',
    subtitleKey: 'search_ai_key_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_api_key',
    keywords: ['api key', 'apikey', 'key', 'secret', 'token', 'bearer', 'paste', '密钥', '草稿', '粘贴', '令牌']
  },
  {
    id: 'ai_key_storage',
    titleKey: 'search_ai_key_storage_title',
    subtitleKey: 'search_ai_key_storage_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_key_storage',
    keywords: ['storage', 'policy', 'encrypt', 'encrypted', 'assetstore', 'huks', 'memory', 'persist', '存储策略', '硬件加密', '内存态', '持久化']
  },
  {
    id: 'ai_model',
    titleKey: 'search_ai_model_title',
    subtitleKey: 'search_ai_model_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_model',
    keywords: ['model', 'models', 'fetch', 'catalog', 'vision', 'reasoning', 'gpt', 'glm', 'deepseek', 'claude', 'gemini', 'qwen', '模型', '拉取模型', '视觉', '推理能力']
  },
  {
    id: 'ai_probe',
    titleKey: 'search_ai_probe_title',
    subtitleKey: 'search_ai_probe_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_probe',
    keywords: ['probe', 'test', 'ping', 'latency', 'connection', 'verify', '探测', '连通性', '测试连接', '延迟']
  },
  {
    id: 'ai_reasoning_effort',
    titleKey: 'search_ai_reasoning_title',
    subtitleKey: 'search_ai_reasoning_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_reasoning_effort',
    keywords: ['reasoning', 'effort', 'thinking', 'low', 'medium', 'high', 'xhigh', '思考强度', '推理强度', '深度思考']
  },
  {
    id: 'ai_system_prompt',
    titleKey: 'search_ai_prompt_title',
    subtitleKey: 'search_ai_prompt_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_system_prompt',
    keywords: ['system prompt', 'prompt', 'persona', 'instruction', '系统提示词', '提示词', '人设']
  },
  {
    id: 'ai_advanced_runtime',
    titleKey: 'search_ai_adv_title',
    subtitleKey: 'search_ai_adv_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_advanced_runtime',
    keywords: ['advanced', 'temperature', 'randomness', 'reset', '高级参数', '温度', '随机性', '恢复默认']
  },
  {
    id: 'ai_context_history',
    titleKey: 'search_ai_ctx_title',
    subtitleKey: 'search_ai_ctx_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_context_history',
    keywords: ['context', 'max context', 'history', 'persist', 'messages', '上下文', '条数', '对话历史', '保留历史']
  },
  {
    id: 'ai_custom_headers',
    titleKey: 'search_ai_headers_title',
    subtitleKey: 'search_ai_headers_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_custom_headers',
    keywords: ['headers', 'custom headers', 'http header', 'json', 'gateway', '请求头', '自定义请求头']
  },
  {
    id: 'ai_timeouts',
    titleKey: 'search_ai_timeouts_title',
    subtitleKey: 'search_ai_timeouts_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 0,
    tab: 'ai',
    aiSubTab: 'config',
    highlightItemId: 'ai_timeouts',
    keywords: ['timeout', 'connect timeout', 'idle timeout', 'read timeout', 'seconds', '超时', '连接超时', '空闲超时']
  },
  {
    id: 'ai_clear_history',
    titleKey: 'search_ai_clear_history_title',
    subtitleKey: 'search_ai_clear_history_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_clear_history',
    keywords: ['ai', 'clear', 'history', 'delete', 'sessions', 'privacy', '清除历史', '清空历史', '删除历史', '会话记录', '清除对话']
  },
  {
    id: 'ai_voice_input',
    titleKey: 'search_ai_voice_title',
    subtitleKey: 'search_ai_voice_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_voice_input',
    keywords: ['asr', 'voice', 'voice input', 'speech', 'auto', 'system', 'cloud', 'copilot', 'corespeech', 'corespeechkit', 'offline', 'whisper', '语音输入', '转写引擎', '识别引擎', '离线', '自动', '云端']
  },
  {
    id: 'ai_speech_source',
    titleKey: 'search_ai_speech_source_title',
    subtitleKey: 'search_ai_speech_source_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_speech_source',
    keywords: ['speech source', 'follow chat', 'custom profile', 'zhipu asr', 'sensevoice', 'groq', 'whisper', '语音来源', '复用对话', '语音预设']
  },
  {
    id: 'ai_speech_endpoint_key',
    titleKey: 'search_ai_speech_ep_title',
    subtitleKey: 'search_ai_speech_ep_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_speech_endpoint_key',
    keywords: ['speech endpoint', 'whisper url', 'whisper key', 'transcription', 'glm-asr', '语音端点', '转写地址', '转写模型', '语音密钥']
  },
  {
    id: 'ai_speech_probe',
    titleKey: 'search_ai_speech_probe_title',
    subtitleKey: 'search_ai_speech_probe_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_speech_probe',
    keywords: ['speech probe', 'test speech', 'asr probe', '语音探测', '转写测试', '语音连通性']
  },
  {
    id: 'ai_vad_segmentation',
    titleKey: 'search_ai_vad_title',
    subtitleKey: 'search_ai_vad_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_vad_segmentation',
    keywords: ['vad', 'voice activity', 'segment', 'threshold', 'db', 'silence', '语音检测', '自动分段', '静音延迟', '分贝阈值']
  },
  {
    id: 'ai_speech_language',
    titleKey: 'search_ai_speech_lang_title',
    subtitleKey: 'search_ai_speech_lang_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_speech_language',
    keywords: ['ai', 'speech', 'asr', 'language', 'prompt', 'hotword', 'auto', 'zh', 'en', 'ja', 'ko', '识别语言', '识别语种', '热词', '听写提示词', '语音语言', '韩语']
  },
  {
    id: 'ai_speech_advanced',
    titleKey: 'search_ai_speech_adv_title',
    subtitleKey: 'search_ai_speech_adv_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 1,
    tab: 'ai',
    aiSubTab: 'speech',
    highlightItemId: 'ai_speech_advanced',
    keywords: ['speech language', 'hotwords', 'prompt', 'asr prompt', 'ko', '识别语种', '热词', '转写提示词']
  },
  {
    id: 'ai_chat_mode',
    titleKey: 'search_ai_chat_mode_title',
    subtitleKey: 'search_ai_chat_mode_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_chat_mode',
    keywords: ['chat mode', 'agent', 'ask', 'copilot mode', '对话模式', '智能代理', '纯问答']
  },
  {
    id: 'copilot_captions',
    titleKey: 'search_ai_captions_title',
    subtitleKey: 'search_ai_captions_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'copilot_captions',
    keywords: ['caption', 'captions', 'subtitle', 'bilingual', 'translated only', 'original only', '字幕', '自动字幕', '双语', '仅译文', '仅原文']
  },
  {
    id: 'copilot_translate',
    titleKey: 'search_ai_translate_title',
    subtitleKey: 'search_ai_translate_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'copilot_translate',
    keywords: ['translate', 'translation', 'target language', 'simultaneous', '同传', '翻译', '目标语种']
  },
  {
    id: 'ai_translation_config',
    titleKey: 'search_ai_trans_config_title',
    subtitleKey: 'search_ai_trans_config_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_translation_config',
    keywords: ['translation', 'caption', 'display', 'bilingual', 'translated', 'original', 'target', 'language', 'local mic', 'zh', 'en', 'ja', 'ko', '实时转译', '实时翻译', '字幕显示', '目标语言', '本端麦克风', '双语对照', '仅译文', '仅原文']
  },
  {
    id: 'ai_translation_mode',
    titleKey: 'search_ai_trans_mode_title',
    subtitleKey: 'search_ai_trans_mode_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_translation_mode',
    keywords: ['room agent', 'prefer room agent', 'local translation', 'local mic', 'microphone', '同传模式', '房间字幕代理', '本机翻译', '本地麦克风']
  },
  {
    id: 'ai_translation_override',
    titleKey: 'search_ai_trans_adv_title',
    subtitleKey: 'search_ai_trans_adv_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_translation_override',
    keywords: ['translation profile', 'translation model', 'translation prompt', 'override', '独立翻译', '翻译配置档', '翻译模型', '翻译提示词']
  },
  {
    id: 'copilot_minutes',
    titleKey: 'search_ai_minutes_title',
    subtitleKey: 'search_ai_minutes_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'copilot_minutes',
    keywords: ['minutes', 'summary', 'clear history', 'history', 'ai history', '纪要', '总结', '清除历史', '清空对话']
  },
  {
    id: 'ai_allow_actions',
    titleKey: 'search_ai_actions_title',
    subtitleKey: 'search_ai_actions_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_allow_actions',
    keywords: ['actions', 'confirm', 'mute', 'camera', 'meeting control', '智能操作', '操作确认', '会中控制']
  },
  {
    id: 'ai_allow_directory',
    titleKey: 'search_ai_account_tools_title',
    subtitleKey: 'search_ai_account_tools_sub',
    page: SettingsPage.AiAssistant,
    subTabIndex: 2,
    tab: 'ai',
    aiSubTab: 'copilot',
    highlightItemId: 'ai_allow_directory',
    keywords: ['account tools', 'schedule', 'contacts', 'directory', 'permission', '账号权限', '日程', '通讯录']
  },
  {
    id: 'about_kernel_diag',
    titleKey: 'page_about',
    subtitleKey: 'kernel_section',
    page: SettingsPage.AboutDiagnostics,
    subTabIndex: 0,
    keywords: ['about', 'update', 'kernel', 'abi', 'diagnostics', 'export', 'crash', '关于', '更新', '内核', '诊断', '导出']
  }
];

export class SettingsSearchIndex {
  public static pageTitle(page: SettingsPage, langCode: string): string {
    switch (page) {
      case SettingsPage.Profile:
        return SettingsStrings.tr('page_profile', langCode);
      case SettingsPage.General:
        return SettingsStrings.tr('page_general', langCode);
      case SettingsPage.AudioVideo:
        return SettingsStrings.tr('page_av', langCode);
      case SettingsPage.ShareProtection:
        return SettingsStrings.tr('page_share', langCode);
      case SettingsPage.SecurityPrivacy:
        return SettingsStrings.tr('page_security', langCode);
      case SettingsPage.AiAssistant:
        return SettingsStrings.tr('page_ai', langCode);
      case SettingsPage.AboutDiagnostics:
        return SettingsStrings.tr('page_about', langCode);
      default:
        return SettingsStrings.tr('page_root', langCode);
    }
  }

  public static aiSubTabLabel(subTab: AiSettingsSubTab, langCode: string): string {
    switch (subTab) {
      case 'speech':
        return SettingsStrings.tr('ai_subtab_speech', langCode);
      case 'copilot':
        return SettingsStrings.tr('ai_subtab_copilot', langCode);
      default:
        return SettingsStrings.tr('ai_subtab_config', langCode);
    }
  }

  private static buildCategoryPath(spec: SearchEntrySpec, langCode: string): string {
    const base: string = SettingsSearchIndex.pageTitle(spec.page, langCode);
    if (spec.page === SettingsPage.AiAssistant && spec.aiSubTab !== undefined) {
      return `${base} · ${SettingsSearchIndex.aiSubTabLabel(spec.aiSubTab, langCode)}`;
    }
    return base;
  }

  public static entries(langCode: string = AppStrings.currentLanguageCode()): Array<SettingsSearchEntry> {
    const out: Array<SettingsSearchEntry> = [];
    for (let i: number = 0; i < ENTRY_SPECS.length; i++) {
      const spec: SearchEntrySpec = ENTRY_SPECS[i];
      out.push({
        id: spec.id,
        title: SettingsStrings.tr(spec.titleKey, langCode),
        subtitle: SettingsStrings.tr(spec.subtitleKey, langCode),
        categoryPath: SettingsSearchIndex.buildCategoryPath(spec, langCode),
        page: spec.page,
        subTabIndex: spec.subTabIndex,
        tab: spec.tab,
        aiSubTab: spec.aiSubTab,
        highlightItemId: spec.highlightItemId,
        keywords: spec.keywords
      });
    }
    return out;
  }

  public static findEntryById(
    id: string,
    langCode: string = AppStrings.currentLanguageCode()
  ): SettingsSearchEntry | null {
    const all: Array<SettingsSearchEntry> = SettingsSearchIndex.entries(langCode);
    for (let i: number = 0; i < all.length; i++) {
      if (all[i].id === id || all[i].highlightItemId === id) {
        return all[i];
      }
    }
    return null;
  }

  public static hotKeywords(langCode: string = AppStrings.currentLanguageCode()): Array<string> {
    return [
      SettingsStrings.tr('kw_ai_model', langCode),
      SettingsStrings.tr('kw_e2ee', langCode),
      SettingsStrings.tr('kw_audio_route', langCode),
      SettingsStrings.tr('kw_appearance', langCode),
      SettingsStrings.tr('kw_recorder', langCode),
      SettingsStrings.tr('kw_kernel_diag', langCode)
    ];
  }

  public static search(
    query: string,
    langCode: string = AppStrings.currentLanguageCode()
  ): Array<SettingsSearchEntry> {
    const normalized: string = query.trim().toLowerCase();
    if (normalized.length === 0) {
      return [];
    }
    const rawTokens: Array<string> = normalized.split(/\s+/);
    const tokens: Array<string> = [];
    for (let i: number = 0; i < rawTokens.length; i++) {
      if (rawTokens[i].length > 0) {
        tokens.push(rawTokens[i]);
      }
    }
    if (tokens.length === 0) {
      return [];
    }

    const allEntries: Array<SettingsSearchEntry> = SettingsSearchIndex.entries(langCode);
    const scored: Array<SettingsSearchEntry> = [];
    const scores: Map<string, number> = new Map<string, number>();

    for (let i: number = 0; i < allEntries.length; i++) {
      const entry: SettingsSearchEntry = allEntries[i];
      const score: number = SettingsSearchIndex.scoreEntry(entry, normalized, tokens);
      if (score > 0) {
        scored.push(entry);
        scores.set(entry.id, score);
      }
    }

    scored.sort((a: SettingsSearchEntry, b: SettingsSearchEntry): number => {
      const sa: number = scores.get(a.id) ?? 0;
      const sb: number = scores.get(b.id) ?? 0;
      return sb - sa;
    });
    return scored;
  }

  private static scoreEntry(
    entry: SettingsSearchEntry,
    fullQuery: string,
    tokens: Array<string>
  ): number {
    const title: string = entry.title.toLowerCase();
    const subtitle: string = entry.subtitle.toLowerCase();
    const path: string = entry.categoryPath.toLowerCase();

    let total: number = 0;
    for (let t: number = 0; t < tokens.length; t++) {
      const tok: string = tokens[t];
      let tokScore: number = 0;
      if (title === tok) {
        tokScore = 100;
      } else if (title.startsWith(tok)) {
        tokScore = 60;
      } else if (title.includes(tok)) {
        tokScore = 40;
      } else {
        for (let k: number = 0; k < entry.keywords.length; k++) {
          const kw: string = entry.keywords[k].toLowerCase();
          if (kw === tok) {
            tokScore = Math.max(tokScore, 35);
          } else if (kw.includes(tok)) {
            tokScore = Math.max(tokScore, 25);
          }
        }
        if (tokScore === 0 && path.includes(tok)) {
          tokScore = 15;
        } else if (tokScore === 0 && subtitle.includes(tok)) {
          tokScore = 10;
        }
      }
      if (tokScore === 0) {
        return 0;
      }
      total += tokScore;
    }

    if (title.includes(fullQuery)) {
      total += 50;
    }
    return total;
  }
}
