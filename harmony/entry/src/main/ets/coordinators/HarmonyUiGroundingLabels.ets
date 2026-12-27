// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';
import { AuthStrings } from 'feature_auth';
import { ContactsStrings } from 'feature_contacts';
import { HomeStrings } from 'feature_home';
import { MeetingStrings } from 'feature_meeting';
import { SettingsStrings } from 'feature_settings';
import { ShareStrings } from 'feature_share';
import { EntryStrings } from '../EntryStrings';

function putLabel(target: Record<string, string>, key: string, value: string): void {
  const trimmed: string = value.trim();
  if (trimmed.length > 0) {
    target[key] = trimmed;
  }
}

export function buildHarmonyUiGroundingLabelsJson(): string {
  const labels: Record<string, string> = {};

  // Shared base labels
  putLabel(labels, 'copilot.mode.agent', AppStrings.get('copilot_mode_agent'));
  putLabel(labels, 'copilot.mode.ask', AppStrings.get('copilot_mode_ask'));
  putLabel(labels, 'copilot.action_approve', AppStrings.get('copilot_approve_btn'));
  putLabel(labels, 'copilot.action_decline', AppStrings.get('copilot_reject_btn'));
  putLabel(labels, 'copilot.e2ee_authorize', AppStrings.get('copilot_e2ee_auth_btn'));
  putLabel(labels, 'copilot.e2ee_revoke', AppStrings.get('copilot_e2ee_revoke_btn'));
  putLabel(labels, 'copilot.voice_input', AppStrings.get('copilot_voice_mic_tooltip'));
  putLabel(labels, 'Enabled', HomeStrings.tr('detail_e2ee_on'));
  putLabel(labels, 'Disabled', HomeStrings.tr('detail_e2ee_off'));

  // Navigation shell
  putLabel(labels, 'nav.home', EntryStrings.tabHome());
  putLabel(labels, 'nav.contacts', EntryStrings.tabContacts());
  putLabel(labels, 'nav.meeting', EntryStrings.tabMeeting());
  putLabel(labels, 'nav.settings', EntryStrings.tabSettings());

  // Sign-in screen
  putLabel(labels, 'auth.tab_sign_in', AuthStrings.tr('tab_account'));
  putLabel(labels, 'auth.tab_register', AuthStrings.tr('tab_register'));
  putLabel(labels, 'auth.remember', AuthStrings.tr('remember_account'));
  putLabel(labels, 'auth.auto_login', AuthStrings.tr('auto_login'));
  putLabel(labels, 'auth.biometric', AuthStrings.tr('biometric_btn'));
  putLabel(labels, 'auth.advanced_server', AuthStrings.tr('advanced_toggle'));
  putLabel(labels, 'auth.server_url', AuthStrings.tr('server_url_label'));
  putLabel(labels, 'auth.reg_url', AuthStrings.tr('reg_url_label'));
  putLabel(labels, 'auth.allow_http', AuthStrings.tr('allow_http_title'));

  // Home lobby
  putLabel(labels, 'home.edit_profile', HomeStrings.tr('profile_edit_title'));
  putLabel(labels, 'home.ai_copilot', HomeStrings.tr('copilot_btn'));
  putLabel(labels, 'home.assistant_card', HomeStrings.tr('assistant_card_title'));
  putLabel(labels, 'home.refresh', HomeStrings.tr('refresh_btn'));
  putLabel(labels, 'home.signed_in_devices', HomeStrings.tr('sessions_sheet_title'));
  putLabel(labels, 'home.quick_meeting', HomeStrings.tr('quick_meeting'));
  putLabel(labels, 'home.join_meeting', HomeStrings.tr('join_meeting'));
  putLabel(labels, 'home.schedule', HomeStrings.tr('pill_schedule'));
  putLabel(labels, 'home.wireless_share', HomeStrings.tr('pill_wireless_share'));
  putLabel(labels, 'home.ai_minutes', HomeStrings.tr('pill_ai_minutes'));
  putLabel(labels, 'home.lobby_copilot', HomeStrings.tr('copilot_lobby_title'));
  putLabel(labels, 'home.today_upcoming', AppStrings.get('grounding_home_today_upcoming'));
  putLabel(labels, 'home.recent_history', AppStrings.get('grounding_home_recent_history'));

  // Contacts workspace
  putLabel(labels, 'contacts.refresh', ContactsStrings.tr('refresh_btn'));
  putLabel(labels, 'contacts.add', ContactsStrings.tr('add_btn'));
  putLabel(labels, 'contacts.search', ContactsStrings.tr('search_placeholder'));
  putLabel(labels, 'contacts.directory_results', AppStrings.get('grounding_contacts_directory_results'));
  putLabel(labels, 'contacts.friend_requests', ContactsStrings.tr('requests_title'));
  putLabel(labels, 'contacts.accept', ContactsStrings.tr('req_accept'));
  putLabel(labels, 'contacts.reject', ContactsStrings.tr('req_reject'));
  putLabel(labels, 'contacts.starred', ContactsStrings.tr('starred_section'));
  putLabel(labels, 'contacts.tab_contacts_groups', ContactsStrings.tr('tab_contacts'));
  putLabel(labels, 'contacts.tab_org', ContactsStrings.tr('tab_org_tree'));
  putLabel(labels, 'contacts.manage_groups', ContactsStrings.tr('groups_manage_btn'));
  putLabel(labels, 'contacts.expand_all', ContactsStrings.tr('org_expand_all'));
  putLabel(labels, 'contacts.collapse_all', ContactsStrings.tr('org_collapse_all'));
  putLabel(labels, 'contacts.load_more', ContactsStrings.tr('org_load_more'));
  putLabel(labels, 'contacts.star', ContactsStrings.tr('detail_star'));
  putLabel(labels, 'contacts.remark', ContactsStrings.tr('detail_remark_label'));
  putLabel(labels, 'contacts.contact_groups', ContactsStrings.tr('detail_groups_label'));
  putLabel(labels, 'contacts.audio_call', ContactsStrings.tr('detail_voice_call'));
  putLabel(labels, 'contacts.video_call', ContactsStrings.tr('detail_video_call'));
  putLabel(labels, 'contacts.invite_meeting', ContactsStrings.tr('detail_invite_meeting'));
  putLabel(labels, 'contacts.add_friend', ContactsStrings.tr('detail_add_friend'));
  putLabel(labels, 'contacts.remove_contact', ContactsStrings.tr('detail_remove_btn'));

  // Settings hierarchy
  putLabel(labels, 'settings.sign_out', SettingsStrings.tr('logout_btn'));
  putLabel(labels, 'settings.profile_account', SettingsStrings.tr('page_profile'));
  putLabel(labels, 'settings.open_minutes', SettingsStrings.tr('profile_minutes_btn'));
  putLabel(labels, 'settings.change_password', SettingsStrings.tr('profile_pwd_section'));
  putLabel(labels, 'settings.group.meeting_media', SettingsStrings.tr('section_prefs'));
  putLabel(labels, 'settings.group.copilot_diag', SettingsStrings.tr('section_ai_diag'));
  putLabel(labels, 'settings.general_appearance', SettingsStrings.tr('page_general'));
  putLabel(labels, 'settings.audio_video', SettingsStrings.tr('page_av'));
  putLabel(labels, 'settings.share_privacy', SettingsStrings.tr('page_share'));
  putLabel(labels, 'settings.security_privacy', SettingsStrings.tr('page_security'));
  putLabel(labels, 'settings.ai_copilot', SettingsStrings.tr('page_ai'));
  putLabel(labels, 'settings.about_diag', SettingsStrings.tr('page_about'));
  putLabel(labels, 'settings.av.video', SettingsStrings.tr('av_tab_video'));
  putLabel(labels, 'settings.av.audio', SettingsStrings.tr('av_tab_audio'));
  putLabel(labels, 'settings.ai.chat_config', SettingsStrings.tr('ai_subtab_config'));
  putLabel(labels, 'settings.ai.speech_asr', SettingsStrings.tr('ai_subtab_speech'));
  putLabel(labels, 'settings.ai.copilot_subtitles', SettingsStrings.tr('ai_subtab_copilot'));

  // Settings options & choice labels
  putLabel(labels, 'settings.theme', SettingsStrings.tr('appearance_section'));
  putLabel(labels, 'theme.system', SettingsStrings.tr('appearance_system'));
  putLabel(labels, 'theme.obsidian', SettingsStrings.tr('appearance_obsidian'));
  putLabel(labels, 'theme.teal', SettingsStrings.tr('appearance_teal'));
  putLabel(labels, 'theme.business_light', SettingsStrings.tr('appearance_light'));
  putLabel(labels, 'settings.bg_effects', SettingsStrings.tr('fx_title'));
  putLabel(labels, 'settings.panel_opacity', SettingsStrings.tr('fx_panel_opacity_label'));
  putLabel(labels, 'settings.bg_idle_power_save', SettingsStrings.tr('fx_idle_power_save_title'));
  putLabel(labels, 'fx.simple', SettingsStrings.tr('fx_off'));
  putLabel(labels, 'fx.nebula', SettingsStrings.tr('fx_nebula'));
  putLabel(labels, 'fx.tide', SettingsStrings.tr('fx_tide'));
  putLabel(labels, 'fx.aurora', SettingsStrings.tr('fx_aurora'));
  putLabel(labels, 'fx.orbit', SettingsStrings.tr('fx_orbit'));
  putLabel(labels, 'fx.bokeh', SettingsStrings.tr('fx_bokeh'));
  putLabel(labels, 'fx.contours', SettingsStrings.tr('fx_contours'));
  putLabel(labels, 'fx.custom', SettingsStrings.tr('fx_custom'));
  putLabel(labels, 'settings.language', SettingsStrings.tr('language_section'));
  putLabel(labels, 'Follow System', SettingsStrings.tr('language_system'));
  putLabel(labels, 'settings.mic_on_join', SettingsStrings.tr('auto_mic_title'));
  putLabel(labels, 'settings.cam_on_join', SettingsStrings.tr('auto_cam_title'));
  putLabel(labels, 'settings.speaker_default', SettingsStrings.tr('auto_speaker_title'));
  putLabel(labels, 'settings.show_network_hud', SettingsStrings.tr('network_hud_title'));
  putLabel(labels, 'settings.keep_screen_on', SettingsStrings.tr('keep_screen_on_title'));
  putLabel(labels, 'settings.mirror_cam', SettingsStrings.tr('camera_mirror_title'));
  putLabel(labels, 'settings.prefer_front_cam', SettingsStrings.tr('prefer_front_cam_title'));
  putLabel(labels, 'settings.video_quality', SettingsStrings.tr('video_quality_section'));
  putLabel(labels, 'settings.encoder_policy', SettingsStrings.tr('video_encoder_section'));
  putLabel(labels, 'harmony.encoder.auto', SettingsStrings.tr('enc_auto'));
  putLabel(labels, 'harmony.encoder.software', SettingsStrings.tr('enc_software'));
  putLabel(labels, 'harmony.encoder.ohos_avcodec', SettingsStrings.tr('enc_avcodec'));
  putLabel(labels, 'settings.video_codec', SettingsStrings.tr('video_codec_pref_section'));
  putLabel(labels, 'harmony.codec.auto', SettingsStrings.tr('codec_auto_title'));
  putLabel(labels, 'harmony.codec.vp8', SettingsStrings.tr('codec_vp8_title'));
  putLabel(labels, 'harmony.codec.vp9', SettingsStrings.tr('codec_vp9_title'));
  putLabel(labels, 'harmony.codec.av1', SettingsStrings.tr('codec_av1_title'));
  putLabel(labels, 'settings.beauty', SettingsStrings.tr('camera_beauty_btn'));
  putLabel(labels, 'settings.audio_route', SettingsStrings.tr('audio_route_section'));
  putLabel(labels, 'audio_route.system', AppStrings.get('media_route_system_default'));
  putLabel(labels, 'audio_route.speaker', AppStrings.get('media_route_speaker'));
  putLabel(labels, 'audio_route.earpiece', AppStrings.get('media_route_earpiece'));
  putLabel(labels, 'audio_route.bluetooth', AppStrings.get('media_route_bluetooth'));
  putLabel(labels, 'audio_route.wired', AppStrings.get('media_route_wired'));
  putLabel(labels, 'audio_route.nearlink', AppStrings.get('media_route_nearlink'));
  putLabel(labels, 'audio_route.usb', AppStrings.get('media_route_usb'));
  putLabel(labels, 'settings.ai_denoise', SettingsStrings.tr('fx_section_title'));
  putLabel(labels, 'settings.wav_recorder', SettingsStrings.tr('recorder_section'));
  putLabel(labels, 'settings.share_audio', SettingsStrings.tr('share_audio_title'));
  putLabel(labels, 'settings.share_privacy_shield', SettingsStrings.tr('share_privacy_title'));
  putLabel(labels, 'settings.share_call_shield', SettingsStrings.tr('share_call_title'));
  putLabel(labels, 'settings.share_floating', SettingsStrings.tr('share_floating_title'));
  putLabel(labels, 'settings.share_high_clarity', SettingsStrings.tr('share_clarity_title'));
  putLabel(labels, 'settings.share_skip_prompt', SettingsStrings.tr('share_skip_title'));
  putLabel(labels, 'share.quality.smooth', ShareStrings.qualitySmooth());
  putLabel(labels, 'share.quality.clarity', ShareStrings.qualityClarity());
  putLabel(labels, 'meeting.share_quality', ShareStrings.qualityPresetTitle());
  putLabel(labels, 'settings.e2ee_default', SettingsStrings.tr('sec_e2ee_title'));
  putLabel(labels, 'settings.trust_user_ca', SettingsStrings.tr('sec_trust_ca_title'));
  putLabel(labels, 'settings.e2ee_key', SettingsStrings.tr('sec_preset_key_title'));
  putLabel(labels, 'settings.biometric', SettingsStrings.tr('sec_biometric_title'));
  putLabel(labels, 'settings.change_password_link', SettingsStrings.tr('sec_account_pwd_btn'));
  putLabel(labels, 'settings.ai.auto_captions', SettingsStrings.tr('ai_auto_captions_title'));
  putLabel(labels, 'settings.ai.bilingual_trans', SettingsStrings.tr('ai_translate_title'));
  putLabel(labels, 'settings.ai.auto_minutes', SettingsStrings.tr('ai_auto_minutes_title'));
  putLabel(labels, 'settings.ai.allow_actions', SettingsStrings.tr('ai_allow_actions_title'));
  putLabel(labels, 'settings.ai.allow_account', SettingsStrings.tr('ai_allow_account_tools_title'));
  putLabel(labels, 'settings.ai.voice_mode', SettingsStrings.tr('ai_settings_voice_mode_title'));
  putLabel(labels, 'settings.ai.asr_mode', SettingsStrings.tr('ai_asr_mode_label'));
  putLabel(labels, 'harmony.asr.offline', SettingsStrings.tr('ai_asr_offline'));
  putLabel(labels, 'harmony.asr.system', SettingsStrings.tr('ai_asr_system'));
  putLabel(labels, 'harmony.asr.whisper', SettingsStrings.tr('ai_asr_whisper'));
  putLabel(labels, 'settings.ai.chat_mode', SettingsStrings.tr('ai_chat_mode_label'));
  putLabel(labels, 'harmony.chat_mode.agent', SettingsStrings.tr('ai_chat_mode_agent'));
  putLabel(labels, 'harmony.chat_mode.ask', SettingsStrings.tr('ai_chat_mode_ask'));
  putLabel(labels, 'settings.ai.caption_mode', SettingsStrings.tr('ai_caption_display_label'));
  putLabel(labels, 'harmony.caption.bilingual', SettingsStrings.tr('ai_caption_bilingual'));
  putLabel(labels, 'harmony.caption.translated', SettingsStrings.tr('ai_caption_translated'));
  putLabel(labels, 'harmony.caption.original', SettingsStrings.tr('ai_caption_original'));
  putLabel(labels, 'settings.ai.trans_mode', SettingsStrings.tr('ai_translation_mode_label'));
  putLabel(labels, 'harmony.trans_mode.room', SettingsStrings.tr('ai_translation_mode_room'));
  putLabel(labels, 'harmony.trans_mode.local', SettingsStrings.tr('ai_translation_mode_local'));
  putLabel(labels, 'settings.ai.translate_lang', SettingsStrings.tr('ai_translate_lang_label'));
  putLabel(labels, 'settings.ai.include_local_mic', SettingsStrings.tr('ai_translation_local_mic_title'));
  putLabel(labels, 'settings.ai.clear_history', SettingsStrings.tr('ai_clear_history_btn'));
  putLabel(labels, 'settings.about.updates', SettingsStrings.tr('about_version_section'));
  putLabel(labels, 'settings.about.kernel', SettingsStrings.tr('kernel_section'));
  putLabel(labels, 'settings.about.evidence', AppStrings.get('grounding_about_evidence'));

  // In-meeting controls
  putLabel(labels, 'meeting.telemetry', MeetingStrings.qosDrawerTitle());
  putLabel(labels, 'meeting.layout_grid', MeetingStrings.layoutLabel('grid'));
  putLabel(labels, 'meeting.layout_speaker', MeetingStrings.layoutLabel('speaker'));
  putLabel(labels, 'meeting.layout_pip', MeetingStrings.layoutLabel('pip'));
  putLabel(labels, 'meeting.landscape', MeetingStrings.landscapeBtn(false));
  putLabel(labels, 'meeting.float', MeetingStrings.manualPipBtn());
  putLabel(labels, 'meeting.leave', MeetingStrings.leave());
  putLabel(labels, 'meeting.mic', MeetingStrings.mic());
  putLabel(labels, 'meeting.audio', MeetingStrings.speaker());
  putLabel(labels, 'meeting.video', MeetingStrings.camera());
  putLabel(labels, 'meeting.share', MeetingStrings.share());
  putLabel(labels, 'meeting.chat', MeetingStrings.chat());
  putLabel(labels, 'meeting.more', MeetingStrings.more());
  putLabel(labels, 'meeting.more_sheet', MeetingStrings.moreSheetTitle());
  putLabel(labels, 'meeting.raise_hand', MeetingStrings.raiseHandTile(false));
  putLabel(labels, 'meeting.captions', MeetingStrings.moreCaptionsTile(false));
  putLabel(labels, 'meeting.participants', MeetingStrings.moreParticipantsTile(0).split(' (')[0].trim());
  putLabel(labels, 'meeting.share_control', MeetingStrings.moreShareProtectionTile(true));
  putLabel(labels, 'meeting.leave_title', MeetingStrings.leaveSheetTitle());
  putLabel(labels, 'meeting.leave_only', MeetingStrings.leaveOnly());
  putLabel(labels, 'meeting.end_all', MeetingStrings.endForAll());
  putLabel(labels, 'meeting.cancel', MeetingStrings.cancel());
  putLabel(labels, 'meeting.qos_network', MeetingStrings.qosTabOverview());
  putLabel(labels, 'meeting.qos_video', MeetingStrings.qosTabVideo());
  putLabel(labels, 'meeting.qos_audio', MeetingStrings.qosTabAudio());
  putLabel(labels, 'meeting.qos_trace', MeetingStrings.qosTabFrameTrace());
  putLabel(labels, 'meeting.qos_diag', MeetingStrings.qosTabDiagnostics());
  putLabel(labels, 'share.active_sheet', ShareStrings.activeSheetTitle());
  putLabel(labels, 'share.pause', ShareStrings.pauseShare());
  putLabel(labels, 'share.resume', ShareStrings.resumeShare());
  putLabel(labels, 'share.annotate', ShareStrings.startAnnotation());
  putLabel(labels, 'share.stop', ShareStrings.stopSharing());
  putLabel(labels, 'share.rotate', ShareStrings.rotateViewport());
  putLabel(labels, 'share.request_control', ShareStrings.requestRemoteControl());
  putLabel(labels, 'share.release_control', ShareStrings.releaseRemoteControl());
  putLabel(labels, 'meeting.ai_copilot_minutes', MeetingStrings.moreCopilotTile());
  putLabel(labels, 'meeting.board', MeetingStrings.whiteboard());
  putLabel(labels, 'meeting.local_recording', MeetingStrings.moreRecordingTile(false, ''));
  putLabel(labels, 'meeting.audio_route_tile', AppStrings.get('grounding_audio_route_tile'));
  putLabel(labels, 'meeting.av_statistics', MeetingStrings.moreTelemetryTile());
  putLabel(labels, 'meeting.share_protection', MeetingStrings.moreShareProtectionTile(false));
  putLabel(labels, 'meeting.voice_mode', MeetingStrings.moreVoiceModeTile(false));
  putLabel(labels, 'meeting.pip', MeetingStrings.morePipTile());
  putLabel(labels, 'meeting.flip_camera', MeetingStrings.moreSwitchCameraTile());
  putLabel(labels, 'meeting.danmaku_send', MeetingStrings.moreDanmakuTile());
  putLabel(labels, 'meeting.danmaku', MeetingStrings.moreDanmakuToggleTile(false));
  putLabel(labels, 'meeting.polls', MeetingStrings.morePollsTile());
  putLabel(labels, 'meeting.effects', MeetingStrings.moreVideoEffectsTile());
  const fxStrings = MeetingStrings.videoEffectsSheetStrings();
  putLabel(labels, 'effects.tab_bg', fxStrings.tabBackground);
  putLabel(labels, 'effects.tab_beauty', fxStrings.tabBeauty);
  putLabel(labels, 'effects.tab_reshape', fxStrings.tabReshape);
  putLabel(labels, 'effects.tab_plugins', fxStrings.tabPlugins);
  putLabel(labels, 'effects.vbg_off', AppStrings.get('effects_vbg_preset_off'));
  putLabel(labels, 'effects.vbg_blur', AppStrings.get('effects_vbg_preset_blur'));
  putLabel(labels, 'effects.vbg_studio', AppStrings.get('effects_vbg_preset_studio_blue'));
  putLabel(labels, 'effects.vbg_office', AppStrings.get('effects_vbg_preset_warm_office'));
  putLabel(labels, 'effects.vbg_mint', AppStrings.get('effects_vbg_preset_mint_glass'));
  putLabel(labels, 'effects.compare_hold', AppStrings.get('effects_compare_original'));
  putLabel(labels, 'effects.compare_active_meeting', AppStrings.get('effects_compare_active_meeting'));
  putLabel(labels, 'effects.ai_ready', AppStrings.get('effects_ai_status_ready'));
  putLabel(labels, 'effects.ai_downloading', AppStrings.get('effects_ai_status_downloading'));
  putLabel(labels, 'effects.ai_fallback', AppStrings.get('effects_ai_status_fallback'));
  putLabel(labels, 'effects.enable_cam_preview', AppStrings.get('effects_preview_enable_cam'));
  putLabel(labels, 'effects.grant_cam_preview', AppStrings.get('effects_preview_grant_cam'));
  putLabel(labels, 'effects.switch_camera', AppStrings.get('effects_switch_camera'));
  putLabel(labels, 'meeting.sip_dialpad', MeetingStrings.moreDtmfTile());
  putLabel(labels, 'meeting.recover_key', MeetingStrings.moreE2eeRecoverTile());
  putLabel(labels, 'meeting.settings', MeetingStrings.moreSettingsTile());
  putLabel(labels, 'copilot.tab_copilot', MeetingStrings.tabAiCopilot());
  putLabel(labels, 'copilot.tab_minutes', MeetingStrings.tabCaptionsMinutes());

  return JSON.stringify(labels);
}
