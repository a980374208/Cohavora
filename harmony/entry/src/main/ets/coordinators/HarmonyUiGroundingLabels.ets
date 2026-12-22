// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';
import { ContactsStrings } from 'feature_contacts';
import { HomeStrings } from 'feature_home';
import { MeetingStrings } from 'feature_meeting';
import { SettingsStrings } from 'feature_settings';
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
  putLabel(labels, 'Simplified Chinese', SettingsStrings.tr('language_zh'));
  putLabel(labels, 'English', SettingsStrings.tr('language_en'));
  putLabel(labels, 'settings.mic_on_join', SettingsStrings.tr('auto_mic_title'));
  putLabel(labels, 'settings.cam_on_join', SettingsStrings.tr('auto_cam_title'));
  putLabel(labels, 'settings.speaker_default', SettingsStrings.tr('auto_speaker_title'));
  putLabel(labels, 'settings.show_network_hud', SettingsStrings.tr('network_hud_title'));
  putLabel(labels, 'settings.keep_screen_on', SettingsStrings.tr('keep_screen_on_title'));
  putLabel(labels, 'settings.mirror_cam', SettingsStrings.tr('camera_mirror_title'));
  putLabel(labels, 'settings.prefer_front_cam', SettingsStrings.tr('prefer_front_cam_title'));
  putLabel(labels, 'settings.video_quality', SettingsStrings.tr('video_quality_section'));
  putLabel(labels, 'settings.encoder_policy', SettingsStrings.tr('video_encoder_section'));
  putLabel(labels, 'harmony.encoder.auto', AppStrings.get('grounding_harmony_encoder_auto'));
  putLabel(labels, 'harmony.encoder.software', AppStrings.get('grounding_harmony_encoder_software'));
  putLabel(labels, 'harmony.encoder.ohos_avcodec', AppStrings.get('grounding_harmony_encoder_ohos_avcodec'));
  putLabel(labels, 'settings.video_codec', SettingsStrings.tr('video_codec_pref_section'));
  putLabel(labels, 'harmony.codec.auto', SettingsStrings.tr('codec_auto_title'));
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
  putLabel(labels, 'share.quality.smooth', AppStrings.get('grounding_share_quality_smooth'));
  putLabel(labels, 'share.quality.clarity', SettingsStrings.tr('share_clarity_title'));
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
  putLabel(labels, 'meeting.participants', MeetingStrings.participantsTitle());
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
  putLabel(labels, 'meeting.sip_dialpad', MeetingStrings.moreDtmfTile());
  putLabel(labels, 'meeting.recover_key', MeetingStrings.moreE2eeRecoverTile());
  putLabel(labels, 'meeting.settings', MeetingStrings.moreSettingsTile());
  putLabel(labels, 'copilot.tab_copilot', MeetingStrings.tabAiCopilot());
  putLabel(labels, 'copilot.tab_minutes', MeetingStrings.tabCaptionsMinutes());

  return JSON.stringify(labels);
}
