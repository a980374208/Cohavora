// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings

enum class SettingsPage(val titleRef: AppStringRef) {
    Root(S.settings_page_root),
    General(S.settings_page_general),
    AudioVideo(S.settings_page_av),
    ShareSecurity(S.settings_page_share_security),
    AiAssistant(S.settings_page_ai),
    About(S.settings_page_about);

    val title: String
        get() = AppStrings.get(titleRef)
}

enum class AvSubTab(val labelRef: AppStringRef) {
    Audio(S.settings_tab_av_audio),
    Video(S.settings_tab_av_video);

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class ShareSecuritySubTab(val labelRef: AppStringRef) {
    Share(S.settings_tab_share),
    E2ee(S.settings_tab_e2ee);

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class AiSubTab(val labelRef: AppStringRef) {
    Config(S.settings_tab_ai_config),
    Speech(S.settings_tab_ai_speech),
    Copilot(S.settings_tab_ai_copilot);

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class AboutSubTab(val labelRef: AppStringRef) {
    Update(S.settings_tab_about_update),
    Diagnostics(S.settings_tab_about_diag);

    val label: String
        get() = AppStrings.get(labelRef)
}

data class SettingsNavRequest(
    val page: SettingsPage,
    val aiSubTab: AiSubTab? = null,
    val returnToCallerOnBack: Boolean = false,
    val nonce: Long = 0L,
    val highlightItemId: String? = null
)

data class SettingsSearchEntry(
    val id: String,
    val title: String,
    val subtitle: String,
    val page: SettingsPage,
    val avSubTab: AvSubTab? = null,
    val shareSecuritySubTab: ShareSecuritySubTab? = null,
    val aiSubTab: AiSubTab? = null,
    val aboutSubTab: AboutSubTab? = null,
    val keywords: List<String> = emptyList(),
    val opensProfileSheet: Boolean = false,
    val opensPasswordSheet: Boolean = false
) {
    val subTabLabel: String?
        get() = avSubTab?.label
            ?: shareSecuritySubTab?.label
            ?: aiSubTab?.label
            ?: aboutSubTab?.label

    val categoryPath: String
        get() = if (subTabLabel != null) "${page.title} · $subTabLabel" else page.title
}

object SettingsSearchIndex {

    private data class EntrySpec(
        val id: String,
        val titleRef: AppStringRef,
        val subtitleRef: AppStringRef,
        val page: SettingsPage,
        val avSubTab: AvSubTab? = null,
        val shareSecuritySubTab: ShareSecuritySubTab? = null,
        val aiSubTab: AiSubTab? = null,
        val aboutSubTab: AboutSubTab? = null,
        val keywords: List<String> = emptyList(),
        val opensProfileSheet: Boolean = false,
        val opensPasswordSheet: Boolean = false
    ) {
        fun toEntry(): SettingsSearchEntry = SettingsSearchEntry(
            id = id,
            title = AppStrings.get(titleRef),
            subtitle = AppStrings.get(subtitleRef),
            page = page,
            avSubTab = avSubTab,
            shareSecuritySubTab = shareSecuritySubTab,
            aiSubTab = aiSubTab,
            aboutSubTab = aboutSubTab,
            keywords = keywords,
            opensProfileSheet = opensProfileSheet,
            opensPasswordSheet = opensPasswordSheet
        )
    }

    private val WHITESPACE_REGEX = Regex("[\\s\\u3000]+")

    private val hotKeywordRefs: List<AppStringRef> = listOf(
        S.settings_hot_kw_ai_model,
        S.settings_hot_kw_e2ee,
        S.settings_hot_kw_audio_route,
        S.settings_hot_kw_appearance,
        S.settings_hot_kw_screen_share,
        S.settings_hot_kw_kernel_diag
    )

    val hotKeywords: List<String>
        get() = hotKeywordRefs.map { AppStrings.get(it) }

    private val entrySpecs: List<EntrySpec> = listOf(
        EntrySpec(
            id = "profile_edit",
            titleRef = S.settings_search_profile_edit_title,
            subtitleRef = S.settings_search_profile_edit_sub,
            page = SettingsPage.Root,
            keywords = listOf(
                "profile", "account", "user", "nickname", "signature", "email", "phone", "avatar",
                "个人资料", "资料", "昵称", "签名", "邮箱", "手机", "头像", "账号"
            ),
            opensProfileSheet = true
        ),
        EntrySpec(
            id = "biometric_login",
            titleRef = S.settings_search_biometric_title,
            subtitleRef = S.settings_search_biometric_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.E2ee,
            keywords = listOf(
                "biometric", "fingerprint", "face", "unlock", "quick", "security", "crypto", "keystore",
                "生物识别", "指纹", "面容", "刷脸", "快捷登录", "免密", "账号安全", "安全"
            )
        ),
        EntrySpec(
            id = "password_change",
            titleRef = S.settings_search_password_title,
            subtitleRef = S.settings_search_password_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.E2ee,
            keywords = listOf(
                "password", "passwd", "security", "login", "account", "change", "reset",
                "修改密码", "登录密码", "改密", "账号安全", "密码"
            ),
            opensPasswordSheet = true
        ),
        EntrySpec(
            id = "logout",
            titleRef = S.settings_search_logout_title,
            subtitleRef = S.settings_search_logout_sub,
            page = SettingsPage.Root,
            keywords = listOf(
                "logout", "signout", "sign out", "exit", "credential", "account",
                "退出", "退出登录", "注销", "登出", "凭据", "账号"
            )
        ),
        EntrySpec(
            id = "workspace_mode",
            titleRef = S.settings_ws_mode_title,
            subtitleRef = S.settings_ws_mode_search_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "workspace", "mode", "channel", "guild", "oopz", "community", "voice channel", "restart",
                "运行模式", "应用模式", "双模式", "频道模式", "会议模式", "社区", "开黑", "语音频道", "服务器", "重启"
            )
        ),
        EntrySpec(
            id = "appearance_mode",
            titleRef = S.settings_search_appearance_title,
            subtitleRef = S.settings_search_appearance_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "theme", "appearance", "dark", "light", "obsidian", "teal", "color", "general",
                "外观", "主题", "深色", "暗夜", "浅色", "亮色", "青岚", "皮肤", "常规"
            )
        ),
        EntrySpec(
            id = "panel_opacity",
            titleRef = S.settings_search_panel_opacity_title,
            subtitleRef = S.settings_search_panel_opacity_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "opacity", "panel opacity", "transparency", "translucent", "glass", "card", "general",
                "透明度", "不透明度", "面板不透明度", "控件透明度", "空间透明度", "半透明", "毛玻璃", "背景特效", "常规"
            )
        ),
        EntrySpec(
            id = "app_language",
            titleRef = S.settings_search_language_title,
            subtitleRef = S.settings_search_language_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "language", "locale", "chinese", "english", "system", "general", "i18n",
                "语言", "界面语言", "中文", "英文", "简体中文", "跟随系统", "切换语言", "常规"
            )
        ),
        EntrySpec(
            id = "auto_mic",
            titleRef = S.settings_auto_mic_title,
            subtitleRef = S.settings_auto_mic_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "mic", "microphone", "mute", "unmute", "join", "auto", "general",
                "入会", "默认", "麦克风", "开麦", "静音", "自动开麦", "常规"
            )
        ),
        EntrySpec(
            id = "auto_cam",
            titleRef = S.settings_auto_cam_title,
            subtitleRef = S.settings_auto_cam_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "cam", "camera", "video", "join", "auto", "general",
                "入会", "默认", "摄像头", "相机", "视频", "自动开画", "常规"
            )
        ),
        EntrySpec(
            id = "network_hud",
            titleRef = S.settings_network_hud_title,
            subtitleRef = S.settings_network_hud_sub,
            page = SettingsPage.General,
            keywords = listOf("qos", "network", "latency", "packet loss", "bitrate", "网络", "延迟", "丢包", "码率")
        ),
        EntrySpec(
            id = "keep_screen_on",
            titleRef = S.settings_keep_screen_on_title,
            subtitleRef = S.settings_keep_screen_on_sub,
            page = SettingsPage.General,
            keywords = listOf(
                "screen", "wakelock", "keep", "display", "sleep", "general",
                "常亮", "息屏", "屏幕", "防休眠", "亮屏", "常规"
            )
        ),
        EntrySpec(
            id = "audio_route",
            titleRef = S.settings_audio_route_title,
            subtitleRef = S.settings_search_audio_route_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Audio,
            keywords = listOf(
                "audio", "route", "speaker", "bluetooth", "sco", "earpiece", "headset", "system",
                "音频", "路由", "扬声器", "外放", "蓝牙", "耳机", "听筒", "跟随系统", "音视频"
            )
        ),
        EntrySpec(
            id = "mic_test",
            titleRef = S.settings_search_mic_test_title,
            subtitleRef = S.settings_search_mic_test_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Audio,
            keywords = listOf(
                "mic", "microphone", "audiorecord", "level", "input", "test", "audio",
                "麦克风", "测试", "电平", "音量", "拾音", "采集", "设备自检", "音视频"
            )
        ),
        EntrySpec(
            id = "speaker_test",
            titleRef = S.settings_search_speaker_test_title,
            subtitleRef = S.settings_search_speaker_test_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Audio,
            keywords = listOf(
                "speaker", "audiotrack", "playback", "output", "test", "tone", "audio",
                "扬声器", "试听", "测试音", "播放", "外放", "输出", "音视频"
            )
        ),
        EntrySpec(
            id = "camera_preview",
            titleRef = S.settings_camera_preview_title,
            subtitleRef = S.settings_search_camera_preview_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Video,
            keywords = listOf(
                "camera", "camera2", "preview", "selfie", "video", "test", "check",
                "beauty", "effects",
                "摄像头", "相机", "预览", "自检", "视频", "音视频", "美颜", "虚拟背景", "背景虚化", "特效"
            )
        ),
        EntrySpec(
            id = "camera_lens",
            titleRef = S.settings_search_camera_lens_title,
            subtitleRef = S.settings_camera_lens_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Video,
            keywords = listOf(
                "camera", "front", "rear", "back", "lens", "switch", "video",
                "前置", "后置", "镜头", "摄像头", "切换", "视频", "音视频"
            )
        ),
        EntrySpec(
            id = "cam_mirror",
            titleRef = S.settings_cam_mirror_title,
            subtitleRef = S.settings_cam_mirror_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Video,
            keywords = listOf(
                "mirror", "flip", "camera", "preview", "selfie", "video",
                "镜像", "翻转", "自拍", "摄像头", "视频", "音视频"
            )
        ),
        EntrySpec(
            id = "video_codec",
            titleRef = S.settings_video_codec_title,
            subtitleRef = S.settings_search_video_codec_sub,
            page = SettingsPage.AudioVideo,
            avSubTab = AvSubTab.Video,
            keywords = listOf(
                "codec", "encoder", "hardware", "mediacodec", "h264", "h.264", "h265", "h.265", "hevc", "av1", "video",
                "编码", "硬件编码", "编解码", "视频", "音视频"
            )
        ),
        EntrySpec(
            id = "share_privacy_shield",
            titleRef = S.settings_share_privacy_shield_title,
            subtitleRef = S.settings_share_privacy_shield_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "screen", "privacy", "shield", "notification", "banner",
                "屏幕共享", "共享", "隐私", "保护盾", "隐私护盾", "通知", "屏蔽"
            )
        ),
        EntrySpec(
            id = "share_system_audio",
            titleRef = S.settings_share_system_audio_title,
            subtitleRef = S.settings_search_share_system_audio_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "screen", "audio", "system", "playback", "sound",
                "屏幕共享", "共享音频", "设备音频", "系统声音", "媒体声音"
            )
        ),
        EntrySpec(
            id = "share_call_protection",
            titleRef = S.settings_share_call_protection_title,
            subtitleRef = S.settings_share_call_protection_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "screen", "call", "protection", "focus", "pause",
                "屏幕共享", "通话保护", "来电", "暂停共享", "音频焦点"
            )
        ),
        EntrySpec(
            id = "share_dnd_protection",
            titleRef = S.settings_search_share_dnd_title,
            subtitleRef = S.settings_search_share_dnd_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "screen", "dnd", "do not disturb", "notification", "notifications", "privacy", "silent", "permission",
                "屏幕共享", "共享", "勿扰", "勿扰模式", "系统勿扰", "通知", "弹窗", "隐私", "权限", "屏蔽"
            )
        ),
        EntrySpec(
            id = "share_status_bar_mask",
            titleRef = S.settings_search_share_status_bar_title,
            subtitleRef = S.settings_search_share_status_bar_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "screen", "status", "bar", "status bar", "statusbar", "crop", "mask", "privacy", "notification",
                "屏幕共享", "共享", "状态栏", "裁剪", "遮罩", "隐私", "顶部", "通知"
            )
        ),
        EntrySpec(
            id = "share_floating_bar",
            titleRef = S.settings_share_floating_bar_title,
            subtitleRef = S.settings_share_floating_bar_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "floating", "overlay", "bar", "window", "pip",
                "屏幕共享", "悬浮", "悬浮窗", "控制栏", "跨应用", "浮窗"
            )
        ),
        EntrySpec(
            id = "share_pre_sheet",
            titleRef = S.settings_share_pre_sheet_title,
            subtitleRef = S.settings_share_pre_sheet_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.Share,
            keywords = listOf(
                "share", "prompt", "confirm", "sheet", "dialog", "privacy",
                "屏幕共享", "保护提示", "确认", "弹窗", "提示"
            )
        ),
        EntrySpec(
            id = "e2ee_default",
            titleRef = S.settings_e2ee_default_title,
            subtitleRef = S.settings_search_e2ee_default_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.E2ee,
            keywords = listOf(
                "e2ee", "encrypt", "encryption", "security", "aes", "gcm", "framecryptor",
                "端到端", "加密", "安全", "默认加密", "端到端加密"
            )
        ),
        EntrySpec(
            id = "e2ee_key",
            titleRef = S.settings_search_e2ee_key_title,
            subtitleRef = S.settings_search_e2ee_key_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.E2ee,
            keywords = listOf(
                "e2ee", "key", "secret", "passphrase", "password", "ascii", "security",
                "密钥", "共享密钥", "密码", "端到端", "加密", "安全"
            )
        ),
        EntrySpec(
            id = "e2ee_status",
            titleRef = S.settings_e2ee_status_title,
            subtitleRef = S.settings_search_e2ee_status_sub,
            page = SettingsPage.ShareSecurity,
            shareSecuritySubTab = ShareSecuritySubTab.E2ee,
            keywords = listOf(
                "e2ee", "status", "framecryptor", "aes", "gcm", "security",
                "加密状态", "安全状态", "端到端", "密钥状态"
            )
        ),
        EntrySpec(
            id = "ai_profiles",
            titleRef = S.settings_search_ai_profiles_title,
            subtitleRef = S.settings_search_ai_profiles_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "profile", "profiles", "preset", "protocol", "dialect",
                "openai", "anthropic", "claude", "gemini", "reasoning", "effort", "probe",
                "test", "connection", "system", "prompt", "temperature", "duplicate",
                "配置档", "多配置", "复制", "预设", "协议", "方言", "思考", "深度", "连接测试", "探测", "提示词", "温度"
            )
        ),
        EntrySpec(
            id = "ai_endpoint",
            titleRef = S.settings_search_ai_endpoint_title,
            subtitleRef = S.settings_search_ai_endpoint_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "copilot", "endpoint", "url", "https", "openai", "baseurl", "api",
                "loopback", "localhost", "127.0.0.1",
                "助手", "地址", "接口", "端点", "服务端点", "大模型", "本地回环"
            )
        ),
        EntrySpec(
            id = "ai_api_key",
            titleRef = S.settings_search_ai_api_key_title,
            subtitleRef = S.settings_search_ai_api_key_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "api", "key", "token", "bearer", "secret", "memory", "save", "clear",
                "助手", "密钥", "令牌", "内存", "密码", "保存密钥", "清除密钥"
            )
        ),
        EntrySpec(
            id = "ai_key_storage",
            titleRef = S.settings_search_ai_key_storage_title,
            subtitleRef = S.settings_search_ai_key_storage_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "api", "key", "keystore", "aes", "gcm", "encrypt", "encrypted",
                "persist", "persistence", "storage", "policy", "memory", "security",
                "密钥", "加密", "持久", "持久化", "策略", "内存", "保存", "存储", "安全"
            )
        ),
        EntrySpec(
            id = "ai_model",
            titleRef = S.settings_search_ai_model_title,
            subtitleRef = S.settings_search_ai_model_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "model", "models", "fetch", "refresh", "catalog", "llm", "gpt", "qwen",
                "claude", "deepseek", "capabilities", "vision", "reasoning",
                "模型", "获取模型", "拉取模型", "刷新模型", "选择模型", "模型选择", "对话模型", "视觉", "助手"
            )
        ),
        EntrySpec(
            id = "ai_reasoning_effort",
            titleRef = S.settings_search_ai_reasoning_title,
            subtitleRef = S.settings_search_ai_reasoning_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "reasoning", "effort", "xhigh", "extra", "max", "thinking", "system", "prompt",
                "思考强度", "推理", "极限", "系统提示词", "角色提示词"
            )
        ),
        EntrySpec(
            id = "ai_advanced_runtime",
            titleRef = S.settings_search_ai_advanced_title,
            subtitleRef = S.settings_search_ai_advanced_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "advanced", "runtime", "temperature", "reset", "defaults", "privacy",
                "高级参数", "运行参数", "温度", "采样温度", "恢复默认", "隐私"
            )
        ),
        EntrySpec(
            id = "ai_context_history",
            titleRef = S.settings_search_ai_context_history_title,
            subtitleRef = S.settings_search_ai_context_history_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "context", "history", "persist", "turns", "messages", "memory",
                "上下文", "消息数", "对话历史", "会话历史", "持久化", "本地保存"
            )
        ),
        EntrySpec(
            id = "ai_clear_history",
            titleRef = S.settings_search_ai_clear_history_title,
            subtitleRef = S.settings_search_ai_clear_history_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "clear", "history", "delete", "sessions", "privacy",
                "清除历史", "清空历史", "删除历史", "会话记录"
            )
        ),
        EntrySpec(
            id = "ai_custom_headers",
            titleRef = S.settings_search_ai_custom_headers_title,
            subtitleRef = S.settings_search_ai_custom_headers_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "header", "headers", "custom", "http", "gateway", "proxy", "auth",
                "请求头", "自定义请求头", "网关", "代理"
            )
        ),
        EntrySpec(
            id = "ai_timeouts",
            titleRef = S.settings_search_ai_timeouts_title,
            subtitleRef = S.settings_search_ai_timeouts_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "timeout", "timeouts", "connect", "idle", "seconds", "network",
                "超时", "连接超时", "空闲超时", "网络超时"
            )
        ),
        EntrySpec(
            id = "ai_allow_actions",
            titleRef = S.settings_search_ai_allow_actions_title,
            subtitleRef = S.settings_search_ai_allow_actions_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "action", "actions", "tool", "tools", "write", "permission",
                "助手", "执行操作", "操作权限", "工具调用", "权限"
            )
        ),
        EntrySpec(
            id = "ai_allow_directory",
            titleRef = S.settings_search_ai_allow_directory_title,
            subtitleRef = S.settings_search_ai_allow_directory_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Config,
            keywords = listOf(
                "ai", "assistant", "directory", "contacts", "org", "schedule", "context", "permission",
                "助手", "账号目录", "通讯录", "联系人", "组织架构", "日程", "权限"
            )
        ),
        EntrySpec(
            id = "ai_voice_input",
            titleRef = S.settings_search_ai_voice_title,
            subtitleRef = S.settings_search_ai_voice_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Speech,
            keywords = listOf(
                "ai", "assistant", "voice", "dictation", "speech", "mic", "microphone", "asr", "stt", "whisper",
                "glm-asr", "sensevoice", "speech key", "system speech",
                "语音", "语音输入", "听写", "转写", "麦克风", "转写密钥", "服务商", "语音识别"
            )
        ),
        EntrySpec(
            id = "ai_speech_source",
            titleRef = S.settings_search_ai_speech_source_title,
            subtitleRef = S.settings_search_ai_speech_source_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Speech,
            keywords = listOf(
                "ai", "speech", "asr", "stt", "source", "profile", "custom", "follow", "whisper",
                "sensevoice", "glm-asr", "same origin",
                "语音来源", "语音配置", "独立语音", "复用对话", "转写地址", "配置档"
            )
        ),
        EntrySpec(
            id = "ai_vad_segmentation",
            titleRef = S.settings_search_ai_vad_title,
            subtitleRef = S.settings_search_ai_vad_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Speech,
            keywords = listOf(
                "ai", "vad", "silence", "threshold", "db", "segment", "auto-segment", "continuous", "commit",
                "自动断句", "静音", "断句", "连续转写", "语音阈值", "静音延迟"
            )
        ),
        EntrySpec(
            id = "ai_speech_language",
            titleRef = S.settings_search_ai_speech_lang_title,
            subtitleRef = S.settings_search_ai_speech_lang_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Speech,
            keywords = listOf(
                "ai", "speech", "asr", "language", "prompt", "hotword", "auto", "zh", "en", "ja",
                "识别语言", "热词", "听写提示词", "语音语言"
            )
        ),
        EntrySpec(
            id = "ai_speech_advanced",
            titleRef = S.settings_search_ai_speech_advanced_title,
            subtitleRef = S.settings_search_ai_speech_advanced_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Speech,
            keywords = listOf(
                "ai", "speech", "asr", "advanced", "headers", "timeout", "idle", "connect",
                "语音高级", "语音请求头", "语音超时", "恢复默认"
            )
        ),
        EntrySpec(
            id = "ai_chat_mode",
            titleRef = S.settings_search_ai_chat_mode_title,
            subtitleRef = S.settings_search_ai_chat_mode_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "ai", "mode", "agent", "ask", "read-only", "tools", "conversation",
                "对话模式", "操作模式", "只读问答", "代理模式"
            )
        ),
        EntrySpec(
            id = "copilot_captions",
            titleRef = S.settings_copilot_captions_title,
            subtitleRef = S.settings_search_copilot_captions_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "copilot", "caption", "captions", "subtitle", "asr", "stt", "speech", "transcript",
                "字幕", "语音字幕", "实时字幕", "转写", "语音识别", "智能协作"
            )
        ),
        EntrySpec(
            id = "copilot_translate",
            titleRef = S.settings_copilot_translate_title,
            subtitleRef = S.settings_search_copilot_translate_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "copilot", "translate", "translation", "bilingual", "language", "caption",
                "翻译", "双语", "实时翻译", "字幕", "中英"
            )
        ),
        EntrySpec(
            id = "ai_translation_config",
            titleRef = S.settings_search_ai_translation_config_title,
            subtitleRef = S.settings_search_ai_translation_config_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "translation", "caption", "display", "bilingual", "translated", "original", "target",
                "language", "local mic",
                "实时转译", "字幕显示", "目标语言", "本端麦克风", "双语对照", "仅译文", "仅原文"
            )
        ),
        EntrySpec(
            id = "ai_translation_mode",
            titleRef = S.settings_search_ai_translation_mode_title,
            subtitleRef = S.settings_search_ai_translation_mode_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "translation", "working mode", "room agent", "prefer room agent", "prefer agent",
                "local only", "local translation", "server agent", "fallback",
                "翻译工作模式", "工作模式", "房间Agent", "房间 AI Agent", "优先使用房间",
                "服务端转译", "仅本机翻译", "本地翻译", "回退本地"
            )
        ),
        EntrySpec(
            id = "ai_translation_override",
            titleRef = S.settings_search_ai_translation_override_title,
            subtitleRef = S.settings_search_ai_translation_override_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "translation", "override", "profile", "prompt", "dedicated", "custom",
                "翻译覆盖", "专用配置", "翻译提示词", "翻译模型"
            )
        ),
        EntrySpec(
            id = "copilot_minutes",
            titleRef = S.settings_copilot_minutes_title,
            subtitleRef = S.settings_search_copilot_minutes_sub,
            page = SettingsPage.AiAssistant,
            aiSubTab = AiSubTab.Copilot,
            keywords = listOf(
                "copilot", "minutes", "summary", "todo", "action", "markdown",
                "纪要", "会议纪要", "待办", "摘要", "总结"
            )
        ),
        EntrySpec(
            id = "app_update",
            titleRef = S.settings_search_app_update_title,
            subtitleRef = S.settings_search_app_update_sub,
            page = SettingsPage.About,
            aboutSubTab = AboutSubTab.Update,
            keywords = listOf(
                "update", "version", "upgrade", "check", "download", "install", "apk", "about",
                "更新", "检查更新", "版本", "升级", "下载", "安装", "关于"
            )
        ),
        EntrySpec(
            id = "kernel_diag",
            titleRef = S.settings_diag_section,
            subtitleRef = S.settings_search_kernel_diag_sub,
            page = SettingsPage.About,
            aboutSubTab = AboutSubTab.Diagnostics,
            keywords = listOf(
                "kernel", "abi", "gles", "gles2", "mediacodec", "probe", "hardware", "diagnostics", "about",
                "内核", "内核诊断", "网络诊断", "硬件", "自检", "重新自检", "渲染", "诊断", "关于"
            )
        ),
        EntrySpec(
            id = "export_diag",
            titleRef = S.settings_search_export_diag_title,
            subtitleRef = S.settings_search_export_diag_sub,
            page = SettingsPage.About,
            aboutSubTab = AboutSubTab.Diagnostics,
            keywords = listOf(
                "diagnostics", "export", "copy", "summary", "log", "events", "redact", "debug", "about",
                "诊断", "诊断包", "导出", "安全摘要", "日志", "事件", "脱敏", "网络诊断", "内核诊断"
            )
        )
    )

    val entries: List<SettingsSearchEntry>
        get() = entrySpecs.map { it.toEntry() }

    fun entryById(id: String): SettingsSearchEntry? =
        entrySpecs.firstOrNull { it.id == id }?.toEntry()

    fun search(query: String): List<SettingsSearchEntry> {
        val normalized = query.trim().lowercase()
        if (normalized.isEmpty()) return emptyList()
        val tokens = normalized.split(WHITESPACE_REGEX).filter { it.isNotEmpty() }
        if (tokens.isEmpty()) return emptyList()

        return entries.mapNotNull { entry ->
            val score = scoreEntry(entry, normalized, tokens)
            if (score > 0) entry to score else null
        }.sortedByDescending { it.second }
            .map { it.first }
    }

    private fun scoreEntry(
        entry: SettingsSearchEntry,
        fullQuery: String,
        tokens: List<String>
    ): Int {
        val title = entry.title.lowercase()
        val subtitle = entry.subtitle.lowercase()
        val path = entry.categoryPath.lowercase()
        val keywords = entry.keywords.map { it.lowercase() }

        var total = 0
        for (token in tokens) {
            val tokenScore = when {
                title == token -> 100
                title.startsWith(token) -> 60
                token in title -> 40
                keywords.any { it == token } -> 35
                keywords.any { token in it } -> 25
                token in path -> 15
                token in subtitle -> 10
                else -> 0
            }
            if (tokenScore == 0) return 0
            total += tokenScore
        }

        if (fullQuery in title) total += 50
        if (keywords.any { it == fullQuery }) total += 30
        return total
    }
}
