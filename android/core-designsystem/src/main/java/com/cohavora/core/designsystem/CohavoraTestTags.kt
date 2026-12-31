// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId

/**
 * Enables Compose testTag -> Android resource-id mapping at the root container or standalone popup root (e.g., ModalBottomSheet),
 * allowing cross-process UI Automator / uiautomator2 to uniquely locate nodes by stable ID just like Windows UIA.
 */
@OptIn(ExperimentalComposeUiApi::class)
fun Modifier.cohavoraSemanticsRoot(): Modifier = this.semantics {
    testTagsAsResourceId = true
}

/**
 * Cross-platform unified UIA / UI Automator stable control identifiers (must not append dynamic random suffixes).
 */
object CohavoraTestTags {
    // Global bottom navigation bar
    const val NAV_BAR = "cohavora_nav_bar"
    const val NAV_TAB_HOME = "cohavora_nav_tab_home"
    const val NAV_TAB_CONTACTS = "cohavora_nav_tab_contacts"
    const val NAV_TAB_MEETING = "cohavora_nav_tab_meeting"
    const val NAV_TAB_SETTINGS = "cohavora_nav_tab_settings"

    // Login / Register / Guest page
    const val LOGIN_SCREEN = "cohavora_login_screen"
    const val LOGIN_TAB_ACCOUNT = "cohavora_login_tab_account"
    const val LOGIN_TAB_REGISTER = "cohavora_login_tab_register"
    const val LOGIN_TAB_GUEST = "cohavora_login_tab_guest"
    const val LOGIN_GUEST_NICKNAME_INPUT = "cohavora_login_guest_nickname_input"
    const val LOGIN_ACCOUNT_INPUT = "cohavora_login_account_input"
    const val LOGIN_PASSWORD_INPUT = "cohavora_login_password_input"
    const val LOGIN_SUBMIT_BTN = "cohavora_login_submit_btn"
    const val LOGIN_RESUME_BTN = "cohavora_login_resume_btn"
    const val LOGIN_ADVANCED_TOGGLE = "cohavora_login_advanced_toggle"
    const val LOGIN_SERVER_URL_INPUT = "cohavora_login_server_url_input"
    const val LOGIN_REG_URL_INPUT = "cohavora_login_reg_url_input"
    const val LOGIN_ALLOW_HTTP_SWITCH = "cohavora_login_allow_http_switch"
    const val LOGIN_ERROR_BANNER = "cohavora_login_error_banner"

    // Home screen and join-meeting sheet
    const val HOME_SCREEN = "cohavora_home_screen"
    const val HOME_QUICK_MEETING_BTN = "cohavora_home_quick_meeting_btn"
    const val HOME_JOIN_MEETING_BTN = "cohavora_home_join_meeting_btn"
    const val HOME_WIRELESS_SHARE_BTN = "cohavora_home_wireless_share_btn"
    const val HOME_WIRELESS_SHARE_SHEET = "cohavora_home_wireless_share_sheet"
    const val HOME_WIRELESS_SHARE_JOIN_BTN = "cohavora_home_wireless_share_join_btn"
    const val HOME_WIRELESS_SHARE_QUICK_BTN = "cohavora_home_wireless_share_quick_btn"
    const val HOME_JOIN_SHEET = "cohavora_home_join_sheet"
    const val HOME_JOIN_CODE_INPUT = "cohavora_home_join_code_input"
    const val HOME_JOIN_PASSWORD_INPUT = "cohavora_home_join_password_input"
    const val HOME_JOIN_MIC_SWITCH = "cohavora_home_join_mic_switch"
    const val HOME_JOIN_CAM_SWITCH = "cohavora_home_join_cam_switch"
    const val HOME_JOIN_E2EE_SWITCH = "cohavora_home_join_e2ee_switch"
    const val HOME_JOIN_E2EE_KEY_INPUT = "cohavora_home_join_e2ee_key_input"
    const val HOME_JOIN_DIRECT_TOGGLE = "cohavora_home_join_direct_toggle"
    const val HOME_JOIN_DIRECT_URL_INPUT = "cohavora_home_join_direct_url_input"
    const val HOME_JOIN_DIRECT_TOKEN_INPUT = "cohavora_home_join_direct_token_input"
    const val HOME_JOIN_SUBMIT_BTN = "cohavora_home_join_submit_btn"

    // In-meeting main screen
    const val MEETING_SCREEN = "cohavora_meeting_screen"
    const val MEETING_TOP_BAR = "cohavora_meeting_top_bar"
    const val MEETING_TITLE = "cohavora_meeting_title"
    const val MEETING_SUBTITLE = "cohavora_meeting_subtitle"
    const val MEETING_SHARE_STATUS_PILL = "cohavora_meeting_share_status_pill"
    const val MEETING_LEAVE_BTN = "cohavora_meeting_leave_btn"
    const val MEETING_STAGE = "cohavora_meeting_stage"
    const val MEETING_LOCAL_SHARE_STAGE = "cohavora_meeting_local_share_stage"
    const val MEETING_SHARE_PAUSED_BANNER = "cohavora_meeting_share_paused_banner"
    const val MEETING_REMOTE_SHARE_BANNER = "cohavora_meeting_remote_share_banner"
    const val MEETING_DOCK = "cohavora_meeting_dock"
    const val MEETING_MIC_BTN = "cohavora_meeting_mic_btn"
    const val MEETING_SPEAKER_BTN = "cohavora_meeting_speaker_btn"
    const val MEETING_CAM_BTN = "cohavora_meeting_cam_btn"
    const val MEETING_SHARE_BTN = "cohavora_meeting_share_btn"
    const val MEETING_WHITEBOARD_BTN = "cohavora_meeting_whiteboard_btn"
    const val MEETING_CHAT_BTN = "cohavora_meeting_chat_btn"
    const val MEETING_MORE_BTN = "cohavora_meeting_more_btn"
    const val MEETING_MORE_SHEET = "cohavora_meeting_more_sheet"
    const val MEETING_MORE_AUDIO_ROUTE_TILE = "cohavora_meeting_more_audio_route_tile"
    const val MEETING_AUDIO_ROUTE_SHEET = "cohavora_meeting_audio_route_sheet"
    const val MEETING_MORE_SHARE_PROTECTION_TILE = "cohavora_meeting_more_share_protection_tile"
    const val MEETING_MORE_SHARE_CONSOLE_TILE = "cohavora_meeting_more_share_console_tile"
    const val MEETING_LEAVE_CONFIRM_SHEET = "cohavora_meeting_leave_confirm_sheet"
    const val MEETING_LEAVE_ONLY_BTN = "cohavora_meeting_leave_only_btn"
    const val MEETING_END_ALL_BTN = "cohavora_meeting_end_all_btn"

    // Redesigned settings page and search navigation
    const val SETTINGS_SEARCH_INPUT = "cohavora_settings_search_input"
    const val SETTINGS_BACK_BTN = "cohavora_settings_back_btn"
    const val SETTINGS_AI_FETCH_MODELS_BTN = "cohavora_settings_ai_fetch_models_btn"
    const val SETTINGS_LANGUAGE_CARD = "cohavora_settings_language_card"
    const val SETTINGS_LANGUAGE_SYSTEM = "cohavora_settings_language_system"
    const val SETTINGS_LANGUAGE_ZH = "cohavora_settings_language_zh"
    const val SETTINGS_LANGUAGE_EN = "cohavora_settings_language_en"

    fun settingsLanguageTag(langId: String): String = when (langId) {
        "system" -> SETTINGS_LANGUAGE_SYSTEM
        "zh_CN" -> SETTINGS_LANGUAGE_ZH
        "en_US" -> SETTINGS_LANGUAGE_EN
        else -> "cohavora_settings_language_${langId.lowercase()}"
    }

    // Screen-share protection bottom sheet and active-share management sheet
    const val SHARE_PROTECT_SHEET = "cohavora_share_protect_sheet"
    const val SHARE_PROTECT_CLOSE_BTN = "cohavora_share_protect_close_btn"
    const val SHARE_PROTECT_AUDIO_SWITCH = "cohavora_share_protect_audio_switch"
    const val SHARE_PROTECT_PRIVACY_SWITCH = "cohavora_share_protect_privacy_switch"
    const val SHARE_PROTECT_CALL_SWITCH = "cohavora_share_protect_call_switch"
    const val SHARE_PROTECT_FLOATING_SWITCH = "cohavora_share_protect_floating_switch"
    const val SHARE_PROTECT_OVERLAY_PERM_BTN = "cohavora_share_protect_overlay_perm_btn"
    const val SHARE_PROTECT_QUALITY_SMOOTH_BTN = "cohavora_share_protect_quality_smooth_btn"
    const val SHARE_PROTECT_QUALITY_CLARITY_BTN = "cohavora_share_protect_quality_clarity_btn"
    const val SHARE_PROTECT_SKIP_CHECKBOX = "cohavora_share_protect_skip_checkbox"
    const val SHARE_PROTECT_START_BTN = "cohavora_share_protect_start_btn"
    const val SHARE_PROTECT_DND_SWITCH = "cohavora_share_protect_dnd_switch"
    const val SHARE_PROTECT_DND_PERM_BTN = "cohavora_share_protect_dnd_perm_btn"
    const val SHARE_PROTECT_STATUS_BAR_SWITCH = "cohavora_share_protect_status_bar_switch"

    const val SHARE_ACTIVE_SHEET = "cohavora_share_active_sheet"
    const val SHARE_ACTIVE_PAUSE_BTN = "cohavora_share_active_pause_btn"
    const val SHARE_ACTIVE_ANNOTATION_BTN = "cohavora_share_active_annotation_btn"
    const val SHARE_ACTIVE_AUDIO_SWITCH = "cohavora_share_active_audio_switch"
    const val SHARE_ACTIVE_PRIVACY_SWITCH = "cohavora_share_active_privacy_switch"
    const val SHARE_ACTIVE_CALL_SWITCH = "cohavora_share_active_call_switch"
    const val SHARE_ACTIVE_FLOATING_SWITCH = "cohavora_share_active_floating_switch"
    const val SHARE_ACTIVE_DND_SWITCH = "cohavora_share_active_dnd_switch"
    const val SHARE_ACTIVE_STATUS_BAR_SWITCH = "cohavora_share_active_status_bar_switch"
    const val SHARE_ACTIVE_CONSOLE_BTN = "cohavora_share_active_console_btn"
    const val SHARE_ACTIVE_STOP_BTN = "cohavora_share_active_stop_btn"

    // In-meeting screen-share floating control bar
    const val SHARE_BAR_EXPANDED = "cohavora_share_bar_expanded"
    const val SHARE_BAR_COLLAPSED = "cohavora_share_bar_collapsed"
    const val SHARE_BAR_STOP_BTN = "cohavora_share_bar_stop_btn"
    const val SHARE_BAR_AUDIO_BTN = "cohavora_share_bar_audio_btn"
    const val SHARE_BAR_COLLAPSE_BTN = "cohavora_share_bar_collapse_btn"

    // Standalone share page console
    const val SHARE_CONSOLE_START_BTN = "cohavora_share_console_start_btn"
    const val SHARE_CONSOLE_AUDIO_TOGGLE_BTN = "cohavora_share_console_audio_toggle_btn"
    const val SHARE_CONSOLE_PAUSE_BTN = "cohavora_share_console_pause_btn"
    const val SHARE_CONSOLE_STOP_BTN = "cohavora_share_console_stop_btn"
    const val SHARE_CONSOLE_BACK_BTN = "cohavora_share_console_back_btn"

    // Integrated screen-share viewport, paged stage, rotation, and speaker floating PiP
    const val MEETING_STAGE_PAGER = "cohavora_meeting_stage_pager"
    const val MEETING_SHARE_VIEWPORT = "cohavora_meeting_share_viewport"
    const val MEETING_SHARE_ZOOM_BADGE = "cohavora_meeting_share_zoom_badge"
    const val MEETING_ROTATE_BTN = "cohavora_meeting_rotate_btn"
    const val MEETING_SPEAKER_PIP = "cohavora_meeting_speaker_pip"
    const val MEETING_SPEAKER_PIP_COLLAPSED = "cohavora_meeting_speaker_pip_collapsed"
    const val MEETING_SHARE_ANNOTATION_BAR = "cohavora_meeting_share_annotation_bar"
    const val MEETING_VOICE_MODE_TILE = "cohavora_meeting_voice_mode_tile"
    const val MEETING_MORE_E2EE_RECOVER_TILE = "cohavora_meeting_more_e2ee_recover_tile"
    const val MEETING_E2EE_RECOVER_SHEET = "cohavora_meeting_e2ee_recover_sheet"
    const val MEETING_E2EE_KEY_INPUT = "cohavora_meeting_e2ee_key_input"
    const val MEETING_E2EE_SUBMIT_BTN = "cohavora_meeting_e2ee_submit_btn"
    const val HOME_ASSISTANT_VOICE_BTN = "cohavora_home_assistant_voice_btn"
    const val MEETING_ASSISTANT_VOICE_BTN = "cohavora_meeting_assistant_voice_btn"
    const val COPILOT_MODE_TOGGLE = "cohavora_copilot_mode_toggle"
    const val COPILOT_HISTORY_BTN = "cohavora_copilot_history_btn"
    const val COPILOT_NEW_CHAT_BTN = "cohavora_copilot_new_chat_btn"
    const val COPILOT_ADD_IMAGE_BTN = "cohavora_copilot_add_image_btn"
    const val COPILOT_CONTEXT_BTN = "cohavora_copilot_context_btn"
    const val COPILOT_SEND_BTN = "cohavora_copilot_send_btn"
    const val COPILOT_STOP_BTN = "cohavora_copilot_stop_btn"
    const val COPILOT_E2EE_AUTH_BTN = "cohavora_copilot_e2ee_auth_btn"
    const val MEETING_COPILOT_TAB_ASSISTANT = "cohavora_meeting_copilot_tab_assistant"
    const val MEETING_COPILOT_TAB_MINUTES = "cohavora_meeting_copilot_tab_minutes"
    const val SETTINGS_AI_PROBE_BTN = "cohavora_settings_ai_probe_btn"
    const val SETTINGS_AI_PROFILE_ADD_BTN = "cohavora_settings_ai_profile_add_btn"
    const val SETTINGS_AI_PROFILE_DUPLICATE_BTN = "cohavora_settings_ai_profile_duplicate_btn"
    const val SETTINGS_AI_PROFILE_DELETE_BTN = "cohavora_settings_ai_profile_delete_btn"
    const val SETTINGS_AI_KEY_STORAGE_SWITCH = "cohavora_settings_ai_key_storage_switch"
    const val SETTINGS_AI_KEY_SAVE_BTN = "cohavora_settings_ai_key_save_btn"
    const val SETTINGS_AI_KEY_CLEAR_BTN = "cohavora_settings_ai_key_clear_btn"
    const val SETTINGS_AI_ADVANCED_TOGGLE = "cohavora_settings_ai_advanced_toggle"
    const val SETTINGS_AI_ADVANCED_RESET_BTN = "cohavora_settings_ai_advanced_reset_btn"
    const val SETTINGS_AI_CLEAR_HISTORY_BTN = "cohavora_settings_ai_clear_history_btn"
    const val SETTINGS_AI_VAD_SWITCH = "cohavora_settings_ai_vad_switch"
    const val SETTINGS_AI_SPEECH_SOURCE_FOLLOW = "cohavora_settings_ai_speech_source_follow"
    const val SETTINGS_AI_SPEECH_SOURCE_CUSTOM = "cohavora_settings_ai_speech_source_custom"
    const val SETTINGS_AI_SPEECH_ADVANCED_TOGGLE = "cohavora_settings_ai_speech_advanced_toggle"
    const val SETTINGS_AI_SPEECH_FETCH_MODELS_BTN = "cohavora_settings_ai_speech_fetch_models_btn"
    const val SETTINGS_AI_TRANSLATION_ADVANCED_TOGGLE = "cohavora_settings_ai_translation_advanced_toggle"
    const val COPILOT_CONFIRM_FOLLOWUP_CHIP = "cohavora_copilot_confirm_followup_chip"
    const val HOME_SCHEDULE_E2EE_SWITCH = "cohavora_home_schedule_e2ee_switch"
    const val SETTINGS_CHANGE_PASSWORD_BTN = "cohavora_settings_change_password_btn"
    const val SETTINGS_PASSWORD_SHEET = "cohavora_settings_password_sheet"
    const val MEETING_MORE_DTMF_TILE = "cohavora_meeting_more_dtmf_tile"
    const val MEETING_DTMF_SHEET = "cohavora_meeting_dtmf_sheet"

    // Dual-mode settings & Oopz community channel workspace
    const val SETTINGS_WORKSPACE_MODE_CARD = "cohavora_settings_workspace_mode_card"
    const val SETTINGS_WORKSPACE_MODE_MEETING = "cohavora_settings_workspace_mode_meeting"
    const val SETTINGS_WORKSPACE_MODE_CHANNEL = "cohavora_settings_workspace_mode_channel"
    const val SETTINGS_WORKSPACE_RESTART_BANNER = "cohavora_settings_workspace_restart_banner"
    const val SETTINGS_WORKSPACE_RESTART_BTN = "cohavora_settings_workspace_restart_btn"
    const val CHANNEL_WORKSPACE_SCREEN = "cohavora_channel_workspace_screen"
    const val CHANNEL_RAIL_FRIENDS_BTN = "cohavora_channel_rail_friends_btn"
    const val CHANNEL_RAIL_ADD_GUILD_BTN = "cohavora_channel_rail_add_guild_btn"
    const val CHANNEL_RAIL_SETTINGS_BTN = "cohavora_channel_rail_settings_btn"
    const val CHANNEL_VOICE_CONSOLE = "cohavora_channel_voice_console"
    const val CHANNEL_VOICE_SHARE_BTN = "cohavora_channel_voice_share_btn"
    const val CHANNEL_VOICE_MIC_BTN = "cohavora_channel_voice_mic_btn"
    const val CHANNEL_VOICE_DEAFEN_BTN = "cohavora_channel_voice_deafen_btn"
    const val CHANNEL_VOICE_DISCONNECT_BTN = "cohavora_channel_voice_disconnect_btn"
}
