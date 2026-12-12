// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import com.cohavora.core.designsystem.S as DesignS
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.feature.contacts.S as ContactsS
import com.cohavora.feature.home.S as HomeS
import com.cohavora.feature.meeting.S as MeetingS
import com.cohavora.feature.settings.S as SettingsS
import org.json.JSONObject

internal object AndroidUiGroundingLabels {
    fun buildJson(): String {
        val obj = JSONObject()
        fun put(key: String, value: String) {
            if (value.isNotBlank()) obj.put(key, value)
        }

        // Shared base labels
        put("copilot.mode.agent", AppStrings.get(DesignS.ds_copilot_mode_agent))
        put("copilot.mode.ask", AppStrings.get(DesignS.ds_copilot_mode_ask))
        put("copilot.e2ee_authorize", AppStrings.get(DesignS.ds_copilot_e2ee_authorize_btn))
        put("copilot.e2ee_revoke", AppStrings.get(DesignS.ds_copilot_e2ee_revoke_btn))
        put("copilot.voice_input", AppStrings.get(DesignS.ds_copilot_voice_start_cd))
        put("Enabled", AppStrings.get(HomeS.home_detail_e2ee_enabled))
        put("Disabled", AppStrings.get(HomeS.home_detail_e2ee_disabled))

        // Navigation shell
        put("nav.meetings", AppStrings.get(DesignS.ds_nav_home))
        put("nav.contacts", AppStrings.get(DesignS.ds_nav_contacts))
        put("nav.in_meeting", AppStrings.get(DesignS.ds_nav_meeting))
        put("nav.settings", AppStrings.get(DesignS.ds_nav_settings))

        // Home / Meetings lobby
        put("home.edit_profile", AppStrings.get(HomeS.home_edit_profile_cd))
        put("home.ai_assistant", AppStrings.get(HomeS.home_ai_assistant))
        put("home.refresh_schedule", AppStrings.get(HomeS.home_refresh_schedule_cd))
        put("home.signed_in_devices", AppStrings.get(HomeS.home_sessions_sheet_title))
        put("home.quick_meeting", AppStrings.get(HomeS.home_quick_meeting))
        put("home.join_meeting", AppStrings.get(HomeS.home_join_by_id))
        put("home.schedule", AppStrings.get(HomeS.home_schedule_pill))
        put("home.wireless_share", AppStrings.get(HomeS.home_wireless_share))
        put("home.lobby_assistant", AppStrings.get(HomeS.home_lobby_assistant_title))
        put("home.new_schedule", AppStrings.get(HomeS.home_new_schedule_link))
        put("home.join_now", AppStrings.get(HomeS.home_btn_join_now))
        put("home.enter", AppStrings.get(HomeS.home_btn_enter))
        put("home.rejoin", AppStrings.get(HomeS.home_btn_return_meeting))
        put("home.copy_invite", AppStrings.get(HomeS.home_copy_invite_btn))
        put("home.edit", AppStrings.get(HomeS.home_edit_schedule_btn))
        put("home.cancel_meeting", AppStrings.get(HomeS.home_cancel_schedule_btn))

        // Contacts workspace
        put("contacts.manage_groups", AppStrings.get(ContactsS.contacts_manage_groups_btn))
        put("contacts.refresh", AppStrings.get(ContactsS.contacts_refresh_cd))
        put("contacts.requests", AppStrings.get(ContactsS.contacts_requests_cd))
        put("contacts.search", AppStrings.get(ContactsS.contacts_search_placeholder))
        put("contacts.new_requests", AppStrings.get(ContactsS.contacts_new_requests_title))
        put("contacts.accept", AppStrings.get(ContactsS.contacts_request_accept))
        put("contacts.decline", AppStrings.get(ContactsS.contacts_request_reject))
        put("contacts.tab_groups", AppStrings.get(ContactsS.contacts_tab_groups))
        put("contacts.tab_org", AppStrings.get(ContactsS.contacts_tab_org_tree))
        put("contacts.voice_call", AppStrings.get(ContactsS.contacts_voice_call_btn))
        put("contacts.video_call", AppStrings.get(ContactsS.contacts_video_call_btn))
        put("contacts.edit_alias_groups", AppStrings.get(ContactsS.contacts_edit_relation_btn))
        put("contacts.add_contact", AppStrings.get(ContactsS.contacts_add_contact_btn))
        put("contacts.favorite", AppStrings.get(ContactsS.contacts_star_cd))
        put("contacts.remove_contact", AppStrings.get(ContactsS.contacts_remove_contact_btn))

        // Settings hierarchy
        put("settings.group.meeting_prefs", AppStrings.get(SettingsS.settings_section_meeting_prefs))
        put("settings.group.ai_collab", AppStrings.get(SettingsS.settings_section_ai_collab))
        put("settings.group.system", AppStrings.get(SettingsS.settings_section_system_support))
        put("settings.general_appearance", AppStrings.get(SettingsS.settings_page_general))
        put("settings.audio_video", AppStrings.get(SettingsS.settings_page_av))
        put("settings.sharing_security", AppStrings.get(SettingsS.settings_page_share_security))
        put("settings.ai_assistant", AppStrings.get(SettingsS.settings_page_ai))
        put("settings.about_diag", AppStrings.get(SettingsS.settings_page_about))
        put("settings.av.audio", AppStrings.get(SettingsS.settings_tab_av_audio))
        put("settings.av.video", AppStrings.get(SettingsS.settings_tab_av_video))
        put("settings.share_tab", AppStrings.get(SettingsS.settings_tab_share))
        put("settings.security_e2ee", AppStrings.get(SettingsS.settings_tab_e2ee))
        put("settings.ai.config", AppStrings.get(SettingsS.settings_tab_ai_config))
        put("settings.ai.speech", AppStrings.get(SettingsS.settings_tab_ai_speech))
        put("settings.ai.copilot", AppStrings.get(SettingsS.settings_tab_ai_copilot))
        put("settings.ai.permissions", AppStrings.get(SettingsS.settings_ai_permissions_section))
        put("settings.about.update", AppStrings.get(SettingsS.settings_tab_about_update))
        put("settings.about.diag", AppStrings.get(SettingsS.settings_tab_about_diag))

        // Settings options & choice labels
        put("settings.theme", AppStrings.get(SettingsS.settings_appearance_section))
        put("theme.obsidian", AppStrings.get(SettingsS.settings_appearance_obsidian))
        put("theme.teal", AppStrings.get(SettingsS.settings_appearance_teal))
        put("theme.business_light", AppStrings.get(SettingsS.settings_appearance_business_light))
        put("settings.language", AppStrings.get(SettingsS.settings_language_section))
        put("settings.mic_on_join", AppStrings.get(SettingsS.settings_auto_mic_title))
        put("settings.cam_on_join", AppStrings.get(SettingsS.settings_auto_cam_title))
        put("settings.show_network_hud", AppStrings.get(SettingsS.settings_network_hud_title))
        put("settings.keep_screen_on", AppStrings.get(SettingsS.settings_keep_screen_on_title))
        put("settings.audio_route", AppStrings.get(SettingsS.settings_audio_route_title))
        put("audio_route.system", AppStrings.get(SettingsS.settings_audio_route_system))
        put("audio_route.speaker", AppStrings.get(SettingsS.settings_audio_route_speaker))
        put("audio_route.bluetooth", AppStrings.get(SettingsS.settings_audio_route_bluetooth))
        put("audio_route.earpiece", AppStrings.get(SettingsS.settings_audio_route_earpiece))
        put("settings.cam_preview", AppStrings.get(SettingsS.settings_camera_preview_title))
        put("settings.preview_cam", AppStrings.get(SettingsS.settings_camera_lens_title))
        put("settings.mirror_preview", AppStrings.get(SettingsS.settings_cam_mirror_title))
        put("settings.cam_resolution", AppStrings.get(SettingsS.settings_camera_video_preset))
        put("settings.hw_encoder", AppStrings.get(SettingsS.settings_video_codec_title))
        put("android.codec.h264", AppStrings.get(SettingsS.settings_codec_h264))
        put("android.codec.h265", AppStrings.get(SettingsS.settings_codec_hevc))
        put("android.codec.av1", AppStrings.get(SettingsS.settings_codec_av1))
        put("settings.share_privacy_shield", AppStrings.get(SettingsS.settings_share_privacy_shield_title))
        put("settings.share_audio", AppStrings.get(SettingsS.settings_share_system_audio_title))
        put("settings.share_call_prot", AppStrings.get(SettingsS.settings_share_call_protection_title))
        put("settings.share_dnd", AppStrings.get(SettingsS.settings_share_dnd_title))
        put("settings.share_floating", AppStrings.get(SettingsS.settings_share_floating_bar_title))
        put("settings.share_prompt", AppStrings.get(SettingsS.settings_share_pre_sheet_title))
        put("share.quality.smooth", ShareQualityMode.Smooth.label)
        put("share.quality.clarity", ShareQualityMode.Clarity.label)
        put("settings.e2ee_default", AppStrings.get(SettingsS.settings_e2ee_default_title))
        put("settings.e2ee_key", AppStrings.get(SettingsS.settings_e2ee_key_label))
        put("settings.ai.allow_actions", AppStrings.get(SettingsS.settings_ai_allow_actions_title))
        put("settings.ai.allow_account", AppStrings.get(SettingsS.settings_ai_allow_directory_title))
        put("settings.ai.auto_captions", AppStrings.get(SettingsS.settings_copilot_captions_title))
        put("settings.ai.bilingual_trans", AppStrings.get(SettingsS.settings_copilot_translate_title))
        put("settings.ai.auto_minutes", AppStrings.get(SettingsS.settings_copilot_minutes_title))

        // In-meeting controls
        put("meeting.pip", AppStrings.get(MeetingS.meeting_pip_desc))
        put("meeting.switch_cam", AppStrings.get(MeetingS.meeting_switch_camera_desc))
        put("meeting.switch_layout", AppStrings.get(MeetingS.meeting_switch_layout_desc))
        put("meeting.leave", AppStrings.get(MeetingS.meeting_leave))
        put("meeting.mic", AppStrings.get(MeetingS.meeting_mic_on))
        put("meeting.speaker_btn", AppStrings.get(MeetingS.meeting_speaker_on))
        put("meeting.audio_off", AppStrings.get(MeetingS.meeting_speaker_muted))
        put("meeting.video", AppStrings.get(MeetingS.meeting_cam_on))
        put("meeting.video_off", AppStrings.get(MeetingS.meeting_cam_off))
        put("meeting.share", AppStrings.get(MeetingS.meeting_share_screen))
        put("meeting.chat", AppStrings.get(MeetingS.meeting_chat))
        put("meeting.more", AppStrings.get(MeetingS.meeting_more))
        put("meeting.more_sheet", AppStrings.get(MeetingS.meeting_more_title))
        put("meeting.raise_hand", AppStrings.get(MeetingS.meeting_more_raise_hand))
        put("meeting.captions", AppStrings.get(MeetingS.meeting_more_show_captions))
        put("meeting.ai_copilot_minutes", AppStrings.get(MeetingS.meeting_copilot_title))
        put("meeting.whiteboard", AppStrings.get(MeetingS.meeting_more_whiteboard))
        put("meeting.local_record", AppStrings.get(MeetingS.meeting_more_local_recording))
        put("meeting.av_stats", AppStrings.get(MeetingS.meeting_more_telemetry))
        put("meeting.share_shield", AppStrings.get(MeetingS.meeting_more_share_protect))
        put("meeting.pip_tile", AppStrings.get(MeetingS.meeting_more_pip))
        put("meeting.dtmf", AppStrings.get(MeetingS.meeting_more_dtmf))
        put("meeting.reenter_key", AppStrings.get(MeetingS.meeting_more_e2ee_recover))
        put("meeting.danmaku", AppStrings.get(MeetingS.meeting_danmaku_show))
        put("meeting.polls", AppStrings.get(MeetingS.meeting_more_polls))
        put("meeting.effects", AppStrings.get(MeetingS.meeting_more_effects))
        put("meeting.settings", AppStrings.get(MeetingS.meeting_more_settings))
        put("copilot.tab_copilot", AppStrings.get(MeetingS.meeting_copilot_tab_assistant))
        put("copilot.tab_minutes", AppStrings.get(MeetingS.meeting_copilot_tab_minutes))

        return obj.toString()
    }
}
