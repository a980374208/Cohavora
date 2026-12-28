// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

/**
 * Cross-platform unified UIA / UI Automator / ArkUI component IDs (1:1 aligned with Android CohavoraTestTags.kt).
 */
export class CohavoraTestTags {
  // Global bottom navigation bar
  public static readonly NAV_BAR: string = 'cohavora_nav_bar';
  public static readonly NAV_TAB_HOME: string = 'cohavora_nav_tab_home';
  public static readonly NAV_TAB_CONTACTS: string = 'cohavora_nav_tab_contacts';
  public static readonly NAV_TAB_MEETING: string = 'cohavora_nav_tab_meeting';
  public static readonly NAV_TAB_SETTINGS: string = 'cohavora_nav_tab_settings';

  // Login / Register / Guest page
  public static readonly LOGIN_SCREEN: string = 'cohavora_login_screen';
  public static readonly LOGIN_TAB_ACCOUNT: string = 'cohavora_login_tab_account';
  public static readonly LOGIN_TAB_REGISTER: string = 'cohavora_login_tab_register';
  public static readonly LOGIN_TAB_GUEST: string = 'cohavora_login_tab_guest';
  public static readonly LOGIN_GUEST_NICKNAME_INPUT: string = 'cohavora_login_guest_nickname_input';
  public static readonly LOGIN_ACCOUNT_INPUT: string = 'cohavora_login_account_input';
  public static readonly LOGIN_PASSWORD_INPUT: string = 'cohavora_login_password_input';
  public static readonly LOGIN_SUBMIT_BTN: string = 'cohavora_login_submit_btn';
  public static readonly LOGIN_RESUME_BTN: string = 'cohavora_login_resume_btn';
  public static readonly LOGIN_ADVANCED_TOGGLE: string = 'cohavora_login_advanced_toggle';
  public static readonly LOGIN_SERVER_URL_INPUT: string = 'cohavora_login_server_url_input';
  public static readonly LOGIN_REG_URL_INPUT: string = 'cohavora_login_reg_url_input';
  public static readonly LOGIN_ALLOW_HTTP_SWITCH: string = 'cohavora_login_allow_http_switch';
  public static readonly LOGIN_ERROR_BANNER: string = 'cohavora_login_error_banner';

  // Home screen and join-meeting sheet
  public static readonly HOME_SCREEN: string = 'cohavora_home_screen';
  public static readonly HOME_QUICK_MEETING_BTN: string = 'cohavora_home_quick_meeting_btn';
  public static readonly HOME_JOIN_MEETING_BTN: string = 'cohavora_home_join_meeting_btn';
  public static readonly HOME_WIRELESS_SHARE_BTN: string = 'cohavora_home_wireless_share_btn';
  public static readonly HOME_WIRELESS_SHARE_SHEET: string = 'cohavora_home_wireless_share_sheet';
  public static readonly HOME_WIRELESS_JOIN_CODE_INPUT: string = 'cohavora_home_wireless_join_code_input';
  public static readonly HOME_WIRELESS_SHARE_JOIN_BTN: string = 'cohavora_home_wireless_share_join_btn';
  public static readonly HOME_WIRELESS_SHARE_QUICK_BTN: string = 'cohavora_home_wireless_share_quick_btn';
  public static readonly HOME_JOIN_SHEET: string = 'cohavora_home_join_sheet';
  public static readonly HOME_JOIN_CODE_INPUT: string = 'cohavora_home_join_code_input';
  public static readonly HOME_JOIN_PASSWORD_INPUT: string = 'cohavora_home_join_password_input';
  public static readonly HOME_JOIN_MIC_SWITCH: string = 'cohavora_home_join_mic_switch';
  public static readonly HOME_JOIN_CAM_SWITCH: string = 'cohavora_home_join_cam_switch';
  public static readonly HOME_JOIN_E2EE_SWITCH: string = 'cohavora_home_join_e2ee_switch';
  public static readonly HOME_JOIN_E2EE_KEY_INPUT: string = 'cohavora_home_join_e2ee_key_input';
  public static readonly HOME_JOIN_DIRECT_TOGGLE: string = 'cohavora_home_join_direct_toggle';
  public static readonly HOME_JOIN_DIRECT_URL_INPUT: string = 'cohavora_home_join_direct_url_input';
  public static readonly HOME_JOIN_DIRECT_TOKEN_INPUT: string = 'cohavora_home_join_direct_token_input';
  public static readonly HOME_JOIN_SUBMIT_BTN: string = 'cohavora_home_join_submit_btn';

  // In-meeting main screen
  public static readonly MEETING_SCREEN: string = 'cohavora_meeting_screen';
  public static readonly MEETING_TOP_BAR: string = 'cohavora_meeting_top_bar';
  public static readonly MEETING_TITLE: string = 'cohavora_meeting_title';
  public static readonly MEETING_SUBTITLE: string = 'cohavora_meeting_subtitle';
  public static readonly MEETING_SHARE_STATUS_PILL: string = 'cohavora_meeting_share_status_pill';
  public static readonly MEETING_LEAVE_BTN: string = 'cohavora_meeting_leave_btn';
  public static readonly MEETING_STAGE: string = 'cohavora_meeting_stage';
  public static readonly MEETING_LOCAL_SHARE_STAGE: string = 'cohavora_meeting_local_share_stage';
  public static readonly MEETING_SHARE_PAUSED_BANNER: string = 'cohavora_meeting_share_paused_banner';
  public static readonly MEETING_SHARE_HIDDEN_BANNER: string = 'cohavora_meeting_share_hidden_banner';
  public static readonly MEETING_REMOTE_SHARE_BANNER: string = 'cohavora_meeting_remote_share_banner';
  public static readonly MEETING_DOCK: string = 'cohavora_meeting_dock';
  public static readonly MEETING_MIC_BTN: string = 'cohavora_meeting_mic_btn';
  public static readonly MEETING_SPEAKER_BTN: string = 'cohavora_meeting_speaker_btn';
  public static readonly MEETING_CAM_BTN: string = 'cohavora_meeting_cam_btn';
  public static readonly MEETING_SHARE_BTN: string = 'cohavora_meeting_share_btn';
  public static readonly MEETING_WHITEBOARD_BTN: string = 'cohavora_meeting_whiteboard_btn';
  public static readonly MEETING_CHAT_BTN: string = 'cohavora_meeting_chat_btn';
  public static readonly MEETING_MORE_BTN: string = 'cohavora_meeting_more_btn';
  public static readonly MEETING_MORE_SHEET: string = 'cohavora_meeting_more_sheet';
  public static readonly MEETING_MORE_AUDIO_ROUTE_TILE: string = 'cohavora_meeting_more_audio_route_tile';
  public static readonly MEETING_AUDIO_ROUTE_SHEET: string = 'cohavora_meeting_audio_route_sheet';
  public static readonly MEETING_MORE_SHARE_PROTECTION_TILE: string = 'cohavora_meeting_more_share_protection_tile';
  public static readonly MEETING_MORE_SHARE_CONSOLE_TILE: string = 'cohavora_meeting_more_share_console_tile';
  public static readonly MEETING_LEAVE_CONFIRM_SHEET: string = 'cohavora_meeting_leave_confirm_sheet';
  public static readonly MEETING_LEAVE_ONLY_BTN: string = 'cohavora_meeting_leave_only_btn';
  public static readonly MEETING_END_ALL_BTN: string = 'cohavora_meeting_end_all_btn';

  // Redesigned settings page and search navigation
  public static readonly SETTINGS_SEARCH_INPUT: string = 'cohavora_settings_search_input';
  public static readonly SETTINGS_BACK_BTN: string = 'cohavora_settings_back_btn';
  public static readonly SETTINGS_AI_FETCH_MODELS_BTN: string = 'cohavora_settings_ai_fetch_models_btn';
  public static readonly SETTINGS_LANGUAGE_CARD: string = 'cohavora_settings_language_card';
  public static readonly SETTINGS_LANGUAGE_SYSTEM: string = 'cohavora_settings_language_system';
  public static readonly SETTINGS_LANGUAGE_ZH: string = 'cohavora_settings_language_zh';
  public static readonly SETTINGS_LANGUAGE_EN: string = 'cohavora_settings_language_en';

  // Screen-share protection bottom sheet and active-share management sheet
  public static readonly SHARE_PROTECT_SHEET: string = 'cohavora_share_protect_sheet';
  public static readonly SHARE_PROTECT_CLOSE_BTN: string = 'cohavora_share_protect_close_btn';
  public static readonly SHARE_PROTECT_AUDIO_SWITCH: string = 'cohavora_share_protect_audio_switch';
  public static readonly SHARE_PROTECT_PRIVACY_SWITCH: string = 'cohavora_share_protect_privacy_switch';
  public static readonly SHARE_PROTECT_CALL_SWITCH: string = 'cohavora_share_protect_call_switch';
  public static readonly SHARE_PROTECT_FLOATING_SWITCH: string = 'cohavora_share_protect_floating_switch';
  public static readonly SHARE_PROTECT_OVERLAY_PERM_BTN: string = 'cohavora_share_protect_overlay_perm_btn';
  public static readonly SHARE_PROTECT_QUALITY_SMOOTH_BTN: string = 'cohavora_share_protect_quality_smooth_btn';
  public static readonly SHARE_PROTECT_QUALITY_CLARITY_BTN: string = 'cohavora_share_protect_quality_clarity_btn';
  public static readonly SHARE_PROTECT_SKIP_CHECKBOX: string = 'cohavora_share_protect_skip_checkbox';
  public static readonly SHARE_PROTECT_START_BTN: string = 'cohavora_share_protect_start_btn';

  public static readonly SHARE_ACTIVE_SHEET: string = 'cohavora_share_active_sheet';
  public static readonly SHARE_ACTIVE_PAUSE_BTN: string = 'cohavora_share_active_pause_btn';
  public static readonly SHARE_ACTIVE_ANNOTATION_BTN: string = 'cohavora_share_active_annotation_btn';
  public static readonly SHARE_ACTIVE_AUDIO_SWITCH: string = 'cohavora_share_active_audio_switch';
  public static readonly SHARE_ACTIVE_PRIVACY_SWITCH: string = 'cohavora_share_active_privacy_switch';
  public static readonly SHARE_ACTIVE_CALL_SWITCH: string = 'cohavora_share_active_call_switch';
  public static readonly SHARE_ACTIVE_FLOATING_SWITCH: string = 'cohavora_share_active_floating_switch';
  public static readonly SHARE_ACTIVE_CONSOLE_BTN: string = 'cohavora_share_active_console_btn';
  public static readonly SHARE_ACTIVE_SWITCH_SOURCE_BTN: string = 'cohavora_share_active_switch_source_btn';
  public static readonly SHARE_ACTIVE_STOP_BTN: string = 'cohavora_share_active_stop_btn';

  // In-meeting screen-share floating control bar
  public static readonly SHARE_BAR_EXPANDED: string = 'cohavora_share_bar_expanded';
  public static readonly SHARE_BAR_COLLAPSED: string = 'cohavora_share_bar_collapsed';
  public static readonly SHARE_BAR_STOP_BTN: string = 'cohavora_share_bar_stop_btn';
  public static readonly SHARE_BAR_AUDIO_BTN: string = 'cohavora_share_bar_audio_btn';
  public static readonly SHARE_BAR_COLLAPSE_BTN: string = 'cohavora_share_bar_collapse_btn';

  // Standalone share page console
  public static readonly SHARE_CONSOLE_START_BTN: string = 'cohavora_share_console_start_btn';
  public static readonly SHARE_CONSOLE_AUDIO_TOGGLE_BTN: string = 'cohavora_share_console_audio_toggle_btn';
  public static readonly SHARE_CONSOLE_PAUSE_BTN: string = 'cohavora_share_console_pause_btn';
  public static readonly SHARE_CONSOLE_STOP_BTN: string = 'cohavora_share_console_stop_btn';
  public static readonly SHARE_CONSOLE_HIDDEN_BANNER: string = 'cohavora_share_console_hidden_banner';
  public static readonly SHARE_CONSOLE_BACK_BTN: string = 'cohavora_share_console_back_btn';

  // Integrated screen-share viewport, paged stage, rotation, and speaker floating PiP
  public static readonly MEETING_STAGE_PAGER: string = 'cohavora_meeting_stage_pager';
  public static readonly MEETING_SHARE_VIEWPORT: string = 'cohavora_meeting_share_viewport';
  public static readonly MEETING_SHARE_ZOOM_BADGE: string = 'cohavora_meeting_share_zoom_badge';
  public static readonly MEETING_ROTATE_BTN: string = 'cohavora_meeting_rotate_btn';
  public static readonly MEETING_SPEAKER_PIP: string = 'cohavora_meeting_speaker_pip';
  public static readonly MEETING_SPEAKER_PIP_COLLAPSED: string = 'cohavora_meeting_speaker_pip_collapsed';
  public static readonly MEETING_SHARE_ANNOTATION_BAR: string = 'cohavora_meeting_share_annotation_bar';
  public static readonly MEETING_VOICE_MODE_TILE: string = 'cohavora_meeting_voice_mode_tile';
  public static readonly MEETING_MORE_E2EE_RECOVER_TILE: string = 'cohavora_meeting_more_e2ee_recover_tile';
  public static readonly MEETING_E2EE_RECOVER_SHEET: string = 'cohavora_meeting_e2ee_recover_sheet';
  public static readonly MEETING_E2EE_KEY_INPUT: string = 'cohavora_meeting_e2ee_key_input';
  public static readonly MEETING_E2EE_SUBMIT_BTN: string = 'cohavora_meeting_e2ee_submit_btn';

  // Copilot panel, AI settings tabs, presets, probe, and profile management
  public static readonly HOME_ASSISTANT_ENTRY_CARD: string = 'cohavora_home_assistant_entry_card';
  public static readonly COPILOT_PANEL: string = 'cohavora_copilot_panel';
  public static readonly COPILOT_MODE_TOGGLE: string = 'cohavora_copilot_mode_toggle';
  public static readonly COPILOT_MODE_AGENT_BTN: string = 'cohavora_copilot_mode_agent_btn';
  public static readonly COPILOT_MODE_ASK_BTN: string = 'cohavora_copilot_mode_ask_btn';
  public static readonly COPILOT_HISTORY_BTN: string = 'cohavora_copilot_history_btn';
  public static readonly COPILOT_NEW_CHAT_BTN: string = 'cohavora_copilot_new_chat_btn';
  public static readonly COPILOT_CONTEXT_BTN: string = 'cohavora_copilot_context_btn';
  public static readonly COPILOT_ADD_IMAGE_BTN: string = 'cohavora_copilot_add_image_btn';
  public static readonly COPILOT_VOICE_BTN: string = 'cohavora_copilot_voice_btn';
  public static readonly COPILOT_VOICE_STATUS_BAR: string = 'cohavora_copilot_voice_status_bar';
  public static readonly COPILOT_VOICE_SETTINGS_BTN: string = 'cohavora_copilot_voice_settings_btn';
  public static readonly COPILOT_PROFILE_SUMMARY_CARD: string = 'cohavora_copilot_profile_summary_card';
  public static readonly COPILOT_HISTORY_NEW_BTN: string = 'cohavora_copilot_history_new_btn';
  public static readonly COPILOT_HISTORY_EXPORT_BTN: string = 'cohavora_copilot_history_export_btn';
  public static readonly COPILOT_INPUT: string = 'cohavora_copilot_input';
  public static readonly COPILOT_SEND_BTN: string = 'cohavora_copilot_send_btn';
  public static readonly COPILOT_STOP_BTN: string = 'cohavora_copilot_stop_btn';
  public static readonly COPILOT_E2EE_AUTH_BTN: string = 'cohavora_copilot_e2ee_auth_btn';
  public static readonly COPILOT_SLASH_MENU: string = 'cohavora_copilot_slash_menu';
  public static readonly COPILOT_CHIP_BAR: string = 'cohavora_copilot_chip_bar';
  public static readonly COPILOT_CONFIRM_FOLLOWUP_CHIP: string = 'cohavora_copilot_confirm_followup_chip';
  public static readonly MEETING_COPILOT_TAB_ASSISTANT: string = 'cohavora_meeting_copilot_tab_assistant';
  public static readonly MEETING_COPILOT_TAB_MINUTES: string = 'cohavora_meeting_copilot_tab_minutes';
  public static readonly SETTINGS_AI_TAB_CONFIG: string = 'cohavora_settings_ai_tab_config';
  public static readonly SETTINGS_AI_TAB_SPEECH: string = 'cohavora_settings_ai_tab_speech';
  public static readonly SETTINGS_AI_TAB_COPILOT: string = 'cohavora_settings_ai_tab_copilot';
  public static readonly SETTINGS_AI_PRESET_BTN: string = 'cohavora_settings_ai_preset_btn';
  public static readonly SETTINGS_AI_PROFILE_SELECTOR: string = 'cohavora_settings_ai_profile_selector';
  public static readonly SETTINGS_AI_PROBE_BTN: string = 'cohavora_settings_ai_probe_btn';
  public static readonly SETTINGS_SPEECH_PROBE_BTN: string = 'cohavora_settings_speech_probe_btn';
  public static readonly SETTINGS_AI_PROFILE_ADD_BTN: string = 'cohavora_settings_ai_profile_add_btn';
  public static readonly SETTINGS_AI_PROFILE_DUPLICATE_BTN: string = 'cohavora_settings_ai_profile_duplicate_btn';
  public static readonly SETTINGS_AI_PROFILE_DELETE_BTN: string = 'cohavora_settings_ai_profile_delete_btn';
  public static readonly SETTINGS_AI_KEY_STORAGE_SWITCH: string = 'cohavora_settings_ai_key_storage_switch';
  public static readonly SETTINGS_AI_API_KEY_DRAFT_INPUT: string = 'cohavora_settings_ai_api_key_draft_input';
  public static readonly SETTINGS_AI_KEY_SAVE_BTN: string = 'cohavora_settings_ai_key_save_btn';
  public static readonly SETTINGS_AI_KEY_CLEAR_BTN: string = 'cohavora_settings_ai_key_clear_btn';
  public static readonly SETTINGS_AI_ADVANCED_TOGGLE: string = 'cohavora_settings_ai_advanced_toggle';
  public static readonly SETTINGS_AI_ADVANCED_RESET_BTN: string = 'cohavora_settings_ai_advanced_reset_btn';
  public static readonly SETTINGS_AI_CLEAR_HISTORY_BTN: string = 'cohavora_settings_ai_clear_history_btn';
  public static readonly SETTINGS_AI_VAD_SWITCH: string = 'cohavora_settings_ai_vad_switch';
  public static readonly SETTINGS_AI_SPEECH_SOURCE_FOLLOW: string = 'cohavora_settings_ai_speech_source_follow';
  public static readonly SETTINGS_AI_SPEECH_SOURCE_CUSTOM: string = 'cohavora_settings_ai_speech_source_custom';
  public static readonly SETTINGS_AI_SPEECH_ADVANCED_TOGGLE: string = 'cohavora_settings_ai_speech_advanced_toggle';
  public static readonly SETTINGS_AI_SPEECH_FETCH_MODELS_BTN: string = 'cohavora_settings_ai_speech_fetch_models_btn';
  public static readonly SETTINGS_AI_TRANSLATION_ADVANCED_TOGGLE: string = 'cohavora_settings_ai_translation_advanced_toggle';
  public static readonly HOME_SCHEDULE_E2EE_SWITCH: string = 'cohavora_home_schedule_e2ee_switch';
  public static readonly SETTINGS_PROFILE_PASSWORD_CARD: string = 'cohavora_settings_profile_password_card';
  public static readonly SETTINGS_PASSWORD_CURRENT_INPUT: string = 'cohavora_settings_password_current_input';
  public static readonly SETTINGS_PASSWORD_NEW_INPUT: string = 'cohavora_settings_password_new_input';
  public static readonly SETTINGS_PASSWORD_CONFIRM_INPUT: string = 'cohavora_settings_password_confirm_input';
  public static readonly SETTINGS_PASSWORD_SUBMIT_BTN: string = 'cohavora_settings_password_submit_btn';
  public static readonly SETTINGS_SECURITY_PASSWORD_BTN: string = 'cohavora_settings_security_password_btn';
  public static readonly MEETING_MORE_DTMF_TILE: string = 'cohavora_meeting_more_dtmf_tile';
  public static readonly MEETING_DTMF_SHEET: string = 'cohavora_meeting_dtmf_sheet';
}
