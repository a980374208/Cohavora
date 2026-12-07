// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AssistantAppUpdateSnapshot
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.MeetingAssistantReadContext
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.normalizeMeetingId
import com.cohavora.core.network.SafeLogRedactor
import org.json.JSONArray
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import java.util.TimeZone

data class MeetingAssistantCommand(
    val toolId: String,
    val args: JSONObject = JSONObject(),
)

internal class AssistantPolicyException(val userMessage: String) : IllegalArgumentException(userMessage)

internal object MeetingAssistantTools {
    enum class Availability {
        InMeetingOnly,
        LobbyOnly,
        Always,
    }

    enum class Tool(
        val id: String,
        val description: String,
        val write: Boolean = false,
        val account: Boolean = false,
        val availability: Availability = Availability.InMeetingOnly,
    ) {
        Overview("get_meeting_overview", "Read current meeting status"),
        Participants("list_participants", "List current meeting participants"),
        Chat("get_recent_chat", "Read recent public meeting chat"),
        Transcript("get_recent_transcripts", "Read recent meeting captions"),
        Telemetry("get_telemetry_snapshot", "Read projected network diagnostics"),
        Preferences("get_client_preferences", "Read supported client preferences", availability = Availability.Always),
        JoinPreferences("get_join_media_preferences", "Read join microphone, camera and camera mirror preferences", availability = Availability.Always),
        ListMediaDevices("list_media_devices", "List available camera, microphone, and speaker devices along with the currently selected camera preference and audio route", availability = Availability.Always),
        GetAppUpdateStatus("get_app_update_status", "Read the application name, current version, update channel support, and current software update status", availability = Availability.Always),
        CheckForUpdates("check_for_updates", "Trigger a software update check and return the current update status", availability = Availability.Always),
        Meetings("list_scheduled_meetings", "List cached scheduled and ongoing meetings", account = true, availability = Availability.Always),
        Meeting("get_scheduled_meeting_detail", "Read a cached meeting by meeting_id", account = true, availability = Availability.Always),
        Contacts("search_contacts", "Search synced personal contacts and org members", account = true, availability = Availability.Always),
        Groups("list_contact_groups", "List synced contact groups", account = true, availability = Availability.Always),
        OrgDepartments("list_org_departments", "List enterprise organization departments and cached members", account = true, availability = Availability.Always),
        ContactRequests("list_contact_requests", "List pending incoming contact requests", account = true, availability = Availability.Always),
        MyProfile("get_my_profile", "Read the signed-in user's personal profile and edit rules", account = true, availability = Availability.Always),
        Mic("set_microphone_muted", "Set your microphone mute state (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        Camera("set_camera_enabled", "Set your camera state (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        Send("send_meeting_chat", "Send public meeting chat (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        Collaboration("control_collaboration_state", "Stop sharing, set supported share quality, or open whiteboard (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        Leave("leave_meeting", "Leave the meeting or, for the host, end it for all (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        Moderation("moderate_participants", "Host only. Mute all, request participant mic/camera, transfer host, remove participant, or update whiteboard permissions (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true),
        UpdatePreferences("update_client_preferences", "Update supported Android client preferences (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, availability = Availability.Always),
        SetJoinMediaPreferences("set_join_media_preferences", "Update join microphone, camera, camera mirror, or preferred front camera preferences (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, availability = Availability.Always),
        ControlAppUpdate("control_app_update", "Download, install, or cancel a client software update (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, availability = Availability.Always),
        JoinOrStartMeeting("join_or_start_meeting", "Join an existing meeting by ID or start an instant quick meeting when not currently in a meeting (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, availability = Availability.LobbyOnly),
        ScheduleMeeting("schedule_meeting", "Schedule a new one-time or recurring meeting (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        UpdateScheduledMeeting("update_scheduled_meeting", "Update an existing scheduled meeting (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        CancelScheduledMeeting("cancel_scheduled_meeting", "Cancel a scheduled meeting by meeting_id (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        ManageContactGroup("manage_contact_group", "Create, rename, reorder, or delete a contact group (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        UpdateContactRelation("update_contact_relation", "Update a contact's star, remark, block state, groups, or remove contact (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        ManageContactRequest("manage_contact_request", "Send, accept, or reject a contact request (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        UpdateMyProfile("update_my_profile", "Update your personal profile (nickname, email, phone, signature) (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always),
        CallContact("call_contact", "Call a contact directly in the lobby or invite a contact into the active meeting (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)", true, account = true, availability = Availability.Always);

        fun isAvailableIn(inMeeting: Boolean, allowInMeetingTools: Boolean = inMeeting): Boolean = when (availability) {
            Availability.Always -> if (this == CallContact && inMeeting) allowInMeetingTools else true
            Availability.InMeetingOnly -> inMeeting && allowInMeetingTools
            Availability.LobbyOnly -> !inMeeting
        }
    }

    data class Invocation(val id: String, val tool: Tool, val arguments: JSONObject)
    data class Action(
        val tool: Tool,
        val preview: String,
        val value: Boolean = false,
        val text: String = "",
        val shareQuality: ShareQualityMode? = null,
        val args: JSONObject = JSONObject(),
    )

    private val availableTimeZones: Set<String> by lazy { TimeZone.getAvailableIDs().toHashSet() }
    private val localDateFormats = listOf(
        "yyyy-MM-dd'T'HH:mm:ss",
        "yyyy-MM-dd'T'HH:mm",
        "yyyy-MM-dd HH:mm:ss",
        "yyyy-MM-dd HH:mm",
        "yyyy/MM/dd HH:mm:ss",
        "yyyy/MM/dd HH:mm",
        "yyyy-MM-dd'T'HH:mm:ss.SSS",
    )

    fun catalog(
        writes: Boolean,
        host: Boolean,
        account: Boolean,
        inMeeting: Boolean = true,
        allowInMeetingTools: Boolean = inMeeting,
    ): JSONArray = JSONArray().apply {
        for (tool in Tool.entries) {
            if (!tool.isAvailableIn(inMeeting, allowInMeetingTools)) continue
            if ((tool.write && !writes) || (tool == Tool.Moderation && (!host || !inMeeting || !allowInMeetingTools)) || (tool.account && !account)) continue
            val properties = JSONObject()
            val required = JSONArray()
            fun field(key: String, type: String, isRequired: Boolean = false, choices: List<String> = emptyList()) {
                val property = JSONObject().put("type", type)
                if (choices.isNotEmpty()) property.put("enum", JSONArray(choices))
                properties.put(key, property)
                if (isRequired) required.put(key)
            }
            fun arrayField(key: String, itemType: String) {
                properties.put(key, JSONObject().put("type", "array").put("items", JSONObject().put("type", itemType)))
            }
            fun scheduleFields() {
                field("title", "string")
                field("start_time", "string")
                field("duration_minutes", "integer")
                field("time_zone", "string")
                field("password", "string")
                field("repeat_type", "string", choices = listOf("None", "Daily", "Weekly", "WeekDay", "Monthly", "Custom"))
                field("repeat_unit", "string", choices = listOf("Day", "Week", "Month"))
                field("repeat_interval", "integer")
                arrayField("repeat_days_of_week", "integer")
                field("repeat_end_time", "string")
                field("repeat_times", "integer")
                field("disable_camera_on_join", "boolean")
                field("disable_microphone_on_join", "boolean")
                field("allow_early_join", "boolean")
                arrayField("invitee_user_ids", "string")
            }
            when (tool) {
                Tool.Chat, Tool.Transcript, Tool.Meetings -> field("limit", "integer")
                Tool.Meeting -> field("meeting_id", "string", true)
                Tool.Contacts -> {
                    field("query", "string")
                    field("limit", "integer")
                    field("favorites_only", "boolean")
                    field("group_id", "string")
                    field("group_name", "string")
                    field("dept_id", "string")
                }
                Tool.Groups -> field("include_members", "boolean")
                Tool.OrgDepartments -> {
                    field("dept_id", "string")
                    field("dept_name", "string")
                }
                Tool.ContactRequests -> {
                    field("status", "string", choices = listOf("all", "pending", "accepted", "rejected"))
                    field("direction", "string", choices = listOf("all", "incoming", "outgoing"))
                }
                Tool.MyProfile -> field("refresh", "boolean")
                Tool.Mic -> field("muted", "boolean", true)
                Tool.Camera -> field("enabled", "boolean", true)
                Tool.Send -> field("message", "string", true)
                Tool.Collaboration -> {
                    field("action", "string", true, listOf("stop_screen_share", "activate_whiteboard", "set_screen_share_quality"))
                    field("resolution", "string", choices = listOf("1080p", "1440p"))
                    field("fps", "integer")
                }
                Tool.Leave -> field("end_for_all", "boolean")
                Tool.Moderation -> {
                    field("action", "string", true, listOf(
                        "mute_all", "set_participant_mic", "set_participant_camera",
                        "transfer_host", "kick_participant", "whiteboard_access",
                    ))
                    field("target_user_id", "string")
                    field("enabled", "boolean")
                    field("muted", "boolean")
                    field("allow_self_unmute", "boolean")
                    field("reason", "string")
                    field("whiteboard_locked", "boolean")
                    field("whiteboard_writers_open", "boolean")
                }
                Tool.UpdatePreferences -> {
                    field("enable_microphone_on_join", "boolean")
                    field("enable_camera_on_join", "boolean")
                    field("mirror_mode", "string", choices = listOf("off", "local_only", "local_and_remote"))
                    field("camera_video_codec", "string", choices = listOf("auto", "h264", "h265", "av1"))
                    field("screen_share_resolution", "string", choices = listOf("1080p", "1440p"))
                    field("screen_share_fps", "integer")
                    field("all_meetings_e2ee", "boolean")
                    field("quick_meetings_e2ee", "boolean")
                    field("theme", "string", choices = listOf("dark", "obsidian", "teal", "light", "business_light"))
                    field("audio_route", "string", choices = listOf("speaker", "bluetooth", "earpiece", "system"))
                    field("keep_screen_on", "boolean")
                    field("prefer_front_camera", "boolean")
                    field("share_privacy_shield", "boolean")
                    field("copilot_auto_captions", "boolean")
                    field("copilot_translate", "boolean")
                    field("copilot_auto_minutes", "boolean")
                }
                Tool.SetJoinMediaPreferences -> {
                    field("enable_microphone_on_join", "boolean")
                    field("enable_camera_on_join", "boolean")
                    field("cam_mirror", "boolean")
                    field("mirror_mode", "string", choices = listOf("off", "local_only", "local_and_remote"))
                    field("prefer_front_camera", "boolean")
                }
                Tool.ControlAppUpdate -> {
                    field("action", "string", true, listOf("download", "install", "cancel"))
                }
                Tool.JoinOrStartMeeting -> {
                    field("mode", "string", true, listOf("join", "quick_meeting"))
                    field("meeting_id", "string")
                    field("password", "string")
                    field("display_name", "string")
                    field("title", "string")
                    field("duration_minutes", "integer")
                    field("enable_microphone_on_join", "boolean")
                    field("enable_camera_on_join", "boolean")
                }
                Tool.ScheduleMeeting -> {
                    scheduleFields()
                    required.put("start_time")
                }
                Tool.UpdateScheduledMeeting -> {
                    scheduleFields()
                    field("meeting_id", "string", true)
                }
                Tool.CancelScheduledMeeting -> {
                    field("meeting_id", "string", true)
                    field("title", "string")
                }
                Tool.ManageContactGroup -> {
                    field("action", "string", true, listOf("create", "rename", "reorder", "delete"))
                    field("name", "string")
                    field("group_id", "string")
                    field("current_name", "string")
                    field("sort_order", "integer")
                }
                Tool.UpdateContactRelation -> {
                    field("target_user_id", "string", true)
                    field("action", "string", choices = listOf("update", "remove"))
                    field("is_favorite", "boolean")
                    field("remark", "string")
                    field("is_blocked", "boolean")
                    arrayField("group_ids", "string")
                    arrayField("group_names", "string")
                    arrayField("add_group_ids", "string")
                    arrayField("add_group_names", "string")
                    arrayField("remove_group_ids", "string")
                    arrayField("remove_group_names", "string")
                }
                Tool.ManageContactRequest -> {
                    field("action", "string", true, listOf("send", "accept", "reject"))
                    field("target_user_id", "string")
                    field("account_or_keyword", "string")
                    field("greeting", "string")
                    field("request_id", "string")
                    field("from_user_id", "string")
                }
                Tool.UpdateMyProfile -> {
                    field("nickname", "string")
                    field("email", "string")
                    field("phone", "string")
                    field("signature", "string")
                }
                Tool.CallContact -> {
                    field("target_user_id", "string", true)
                    field("media_type", "string", choices = listOf("audio", "video"))
                }
                else -> Unit
            }
            val schema = JSONObject().put("type", "object").put("properties", properties)
                .put("required", required).put("additionalProperties", false)
            put(JSONObject().put("type", "function").put("function", JSONObject()
                .put("name", tool.id).put("description", tool.description).put("parameters", schema)))
        }
    }

    fun invocation(
        calls: JSONArray,
        writes: Boolean,
        host: Boolean,
        account: Boolean,
        inMeeting: Boolean = true,
    ): Invocation {
        require(calls.length() == 1)
        return parseSingleInvocation(calls.getJSONObject(0), writes, host, account, inMeeting, inMeeting)
    }

    fun invocations(
        calls: JSONArray,
        writes: Boolean,
        host: Boolean,
        account: Boolean,
        inMeeting: Boolean = true,
        allowInMeetingTools: Boolean = inMeeting,
    ): List<Invocation> {
        require(calls.length() in 1..6)
        return (0 until calls.length()).map { idx ->
            parseSingleInvocation(calls.getJSONObject(idx), writes, host, account, inMeeting, allowInMeetingTools)
        }
    }

    internal fun parseSingleInvocation(
        call: JSONObject,
        writes: Boolean,
        host: Boolean,
        account: Boolean,
        inMeeting: Boolean = true,
        allowInMeetingTools: Boolean = inMeeting,
    ): Invocation {
        require(call.opt("type") == "function")
        val id = call.opt("id") as? String ?: error("call ID")
        require(id.matches(Regex("[A-Za-z0-9_-]{1,128}")))
        val function = call.getJSONObject("function")
        val name = function.opt("name") as? String ?: error("tool name")
        val tool = Tool.entries.firstOrNull { it.id == name } ?: error("tool unavailable")
        if (!tool.isAvailableIn(inMeeting, allowInMeetingTools)) {
            if (tool == Tool.JoinOrStartMeeting) {
                throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_already_in_meeting))
            }
            throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_not_in_meeting))
        }
        require((writes || !tool.write) && ((host && inMeeting && allowInMeetingTools) || tool != Tool.Moderation) && (account || !tool.account))
        val raw = function.opt("arguments") as? String ?: error("arguments")
        require(raw.length <= 4096)
        return Invocation(id, tool, JSONObject(raw))
    }

    internal fun formatToolDisplayName(toolId: String): String =
        toolId.trim().replace('_', ' ').ifBlank { "tool" }

    fun action(call: Invocation, host: Boolean): Action = action(
        call = call,
        state = MeetingRoomUiState(),
        host = host,
        context = MeetingAssistantReadContext(AppSettingsState(), emptyList(), emptyList(), emptyList(), false),
        inMeeting = true,
    )

    fun action(
        call: Invocation,
        state: MeetingRoomUiState,
        host: Boolean,
        context: MeetingAssistantReadContext,
        inMeeting: Boolean = true,
        allowInMeetingTools: Boolean = inMeeting,
    ): Action {
        if (!call.tool.isAvailableIn(inMeeting, allowInMeetingTools)) {
            if (call.tool == Tool.JoinOrStartMeeting) {
                throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_already_in_meeting))
            }
            throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_tool_unavailable))
        }
        val args = call.arguments
        return when (call.tool) {
            Tool.Mic -> {
                onlyKeys(args, "muted")
                val muted = boolArg(args, "muted")
                Action(
                    call.tool,
                    if (muted) AppStrings.get(S.media_assistant_preview_mute_mic) else AppStrings.get(S.media_assistant_preview_unmute_mic),
                    muted,
                )
            }
            Tool.Camera -> {
                onlyKeys(args, "enabled")
                val enabled = boolArg(args, "enabled")
                Action(
                    call.tool,
                    if (enabled) AppStrings.get(S.media_assistant_preview_enable_cam) else AppStrings.get(S.media_assistant_preview_disable_cam),
                    enabled,
                )
            }
            Tool.Send -> {
                onlyKeys(args, "message")
                val text = (args.opt("message") as? String)?.trim().orEmpty()
                require(text.length in 1..1000 && text.none { it.isISOControl() && it != '\n' })
                Action(call.tool, AppStrings.get(S.media_assistant_preview_send_chat, text.take(160)), text = text)
            }
            Tool.Collaboration -> {
                when (args.opt("action")) {
                    "stop_screen_share" -> {
                        onlyKeys(args, "action")
                        Action(call.tool, AppStrings.get(S.media_assistant_preview_stop_share))
                    }
                    "activate_whiteboard" -> {
                        onlyKeys(args, "action")
                        Action(call.tool, AppStrings.get(S.media_assistant_preview_open_whiteboard), true)
                    }
                    "set_screen_share_quality" -> {
                        onlyKeys(args, "action", "resolution", "fps")
                        val fps = parseExactLong(args.opt("fps"))?.toInt()
                        val mode = when (args.opt("resolution") to fps) {
                            "1080p" to 30 -> ShareQualityMode.Smooth
                            "1440p" to 20 -> ShareQualityMode.Clarity
                            else -> error("screen share preset unavailable")
                        }
                        Action(
                            call.tool,
                            AppStrings.get(S.media_assistant_preview_set_share_quality, mode.label),
                            shareQuality = mode,
                        )
                    }
                    else -> error("collaboration unavailable")
                }
            }
            Tool.Leave -> {
                onlyKeys(args, "end_for_all")
                val end = args.has("end_for_all") && boolArg(args, "end_for_all")
                require(!end || host)
                Action(
                    call.tool,
                    if (end) AppStrings.get(S.media_assistant_preview_end_meeting) else AppStrings.get(S.media_assistant_preview_leave_meeting),
                    value = end,
                    args = JSONObject().put("end_for_all", end),
                )
            }
            Tool.Moderation -> prepareModeration(args, state, host, context)
            Tool.UpdatePreferences -> prepareUpdatePreferences(args)
            Tool.SetJoinMediaPreferences -> prepareSetJoinMediaPreferences(args, context)
            Tool.ControlAppUpdate -> prepareControlAppUpdate(args, state, context, inMeeting)
            Tool.JoinOrStartMeeting -> prepareJoinOrStartMeeting(args, state, context, inMeeting)
            Tool.ScheduleMeeting -> prepareScheduleMeeting(args, context, isUpdate = false)
            Tool.UpdateScheduledMeeting -> prepareScheduleMeeting(args, context, isUpdate = true)
            Tool.CancelScheduledMeeting -> {
                require(context.accountDirectoryAllowed)
                onlyKeys(args, "meeting_id", "title")
                val meetingId = cleanTextArg(args, "meeting_id", 64)
                require(meetingId.isNotEmpty())
                val title = if (args.has("title") && !args.isNull("title")) cleanTextArg(args, "title", 128) else ""
                val knownTitle = title.ifEmpty {
                    context.meetings.firstOrNull { it.id == meetingId || it.meetingCode == meetingId }?.title.orEmpty()
                }
                val preview = if (knownTitle.isEmpty()) {
                    AppStrings.get(S.media_assistant_preview_cancel_meeting, meetingId)
                } else {
                    AppStrings.get(S.media_assistant_preview_cancel_meeting_named, safe(knownTitle), meetingId)
                }
                Action(call.tool, preview, args = JSONObject().put("meeting_id", meetingId))
            }
            Tool.ManageContactGroup -> prepareManageContactGroup(args, context)
            Tool.UpdateContactRelation -> prepareUpdateContactRelation(args, context)
            Tool.ManageContactRequest -> prepareManageContactRequest(args, context)
            Tool.UpdateMyProfile -> prepareUpdateMyProfile(args, context)
            Tool.CallContact -> {
                require(context.accountDirectoryAllowed)
                onlyKeys(args, "target_user_id", "media_type")
                val targetId = cleanTextArg(args, "target_user_id", 128)
                require(targetId.isNotEmpty() && targetId != context.accountUserId)
                val contact = context.contacts.firstOrNull { it.userId == targetId }
                require(contact?.isBlocked != true)
                val mediaRaw = if (args.has("media_type") && !args.isNull("media_type")) {
                    cleanTextArg(args, "media_type", 16).lowercase(Locale.ROOT)
                } else "video"
                require(mediaRaw == "audio" || mediaRaw == "video")
                val displayName = contact?.name?.ifBlank { targetId }
                    ?: findOrgMemberName(context, targetId)
                    ?: targetId
                val safeName = safe(displayName)
                val mode = if (inMeeting) "meeting_invite" else "direct_call"
                val preview = when {
                    inMeeting -> AppStrings.get(S.media_assistant_preview_call_contact, safeName)
                    mediaRaw == "audio" -> AppStrings.get(S.media_assistant_preview_direct_audio_call, safeName)
                    else -> AppStrings.get(S.media_assistant_preview_direct_video_call, safeName)
                }
                Action(
                    call.tool,
                    preview,
                    args = JSONObject()
                        .put("target_user_id", targetId)
                        .put("media_type", mediaRaw)
                        .put("display_name", safeName)
                        .put("mode", mode),
                )
            }
            else -> error("read-only tool")
        }
    }

    private fun boolArg(args: JSONObject, key: String): Boolean =
        args.opt(key) as? Boolean ?: error("invalid boolean")

    private fun intArg(args: JSONObject, key: String): Int =
        parseExactLong(args.opt(key))?.takeIf { it in Int.MIN_VALUE..Int.MAX_VALUE }?.toInt()
            ?: error("invalid integer")

    private fun cleanTextArg(args: JSONObject, key: String, maxLen: Int): String {
        val raw = (args.opt(key) as? String ?: error("invalid string")).trim()
        require(raw.length <= maxLen && raw.none { it.isISOControl() })
        return raw
    }

    private fun onlyKeys(args: JSONObject, vararg keys: String) {
        require(args.keys().asSequence().all { it in keys })
    }

    private fun prepareModeration(
        args: JSONObject,
        state: MeetingRoomUiState,
        host: Boolean,
        context: MeetingAssistantReadContext,
    ): Action {
        require(host)
        val act = cleanTextArg(args, "action", 32).lowercase(Locale.ROOT)
        val norm = JSONObject().put("action", act)
        return when (act) {
            "mute_all" -> {
                onlyKeys(args, "action", "muted", "allow_self_unmute")
                val muted = if (args.has("muted")) boolArg(args, "muted") else true
                val allowSelf = if (args.has("allow_self_unmute")) boolArg(args, "allow_self_unmute") else true
                norm.put("muted", muted).put("allow_self_unmute", allowSelf)
                Action(
                    Tool.Moderation,
                    if (muted) AppStrings.get(S.media_assistant_preview_mute_all) else AppStrings.get(S.media_assistant_preview_unmute_all),
                    value = muted,
                    args = norm,
                )
            }
            "whiteboard_access" -> {
                onlyKeys(args, "action", "whiteboard_locked", "whiteboard_writers_open")
                val hasLocked = args.has("whiteboard_locked") && !args.isNull("whiteboard_locked")
                val hasOpen = args.has("whiteboard_writers_open") && !args.isNull("whiteboard_writers_open")
                require(hasLocked || hasOpen)
                val lines = ArrayList<String>()
                var lockFlag = false
                if (hasLocked) {
                    lockFlag = boolArg(args, "whiteboard_locked")
                    norm.put("whiteboard_locked", lockFlag)
                    lines.add(
                        AppStrings.get(
                            if (lockFlag) S.media_assistant_preview_wb_lock else S.media_assistant_preview_wb_unlock,
                        ),
                    )
                }
                if (hasOpen) {
                    val open = boolArg(args, "whiteboard_writers_open")
                    norm.put("whiteboard_writers_open", open)
                    lines.add(
                        AppStrings.get(
                            if (open) S.media_assistant_preview_wb_allow_writers else S.media_assistant_preview_wb_host_only,
                        ),
                    )
                }
                Action(Tool.Moderation, lines.joinToString("\n"), value = lockFlag, args = norm)
            }
            "set_participant_mic", "set_participant_camera", "transfer_host", "kick_participant" -> {
                val targetId = cleanTextArg(args, "target_user_id", 128)
                require(targetId.isNotEmpty() && !targetId.startsWith("lk-agent-") && targetId != context.accountUserId)
                val target = state.participants.firstOrNull { it.identity == targetId }
                require(target != null && !target.isLocal)
                val displayName = safe(target.displayName.ifBlank { targetId })
                norm.put("target_user_id", targetId).put("display_name", displayName)
                when (act) {
                    "set_participant_mic" -> {
                        onlyKeys(args, "action", "target_user_id", "enabled")
                        val enabled = boolArg(args, "enabled")
                        norm.put("enabled", enabled)
                        val preview = AppStrings.get(
                            if (enabled) S.media_assistant_preview_request_mic else S.media_assistant_preview_mute_participant,
                            displayName,
                        )
                        Action(Tool.Moderation, preview, value = enabled, args = norm)
                    }
                    "set_participant_camera" -> {
                        onlyKeys(args, "action", "target_user_id", "enabled")
                        val enabled = boolArg(args, "enabled")
                        norm.put("enabled", enabled)
                        val preview = AppStrings.get(
                            if (enabled) S.media_assistant_preview_request_cam else S.media_assistant_preview_disable_participant_cam,
                            displayName,
                        )
                        Action(Tool.Moderation, preview, value = enabled, args = norm)
                    }
                    "transfer_host" -> {
                        onlyKeys(args, "action", "target_user_id")
                        Action(Tool.Moderation, AppStrings.get(S.media_assistant_preview_transfer_host, displayName), args = norm)
                    }
                    else -> {
                        onlyKeys(args, "action", "target_user_id", "reason")
                        val reason = if (args.has("reason") && !args.isNull("reason")) cleanTextArg(args, "reason", 128) else ""
                        if (reason.isNotEmpty()) norm.put("reason", reason)
                        val preview = if (reason.isEmpty()) {
                            AppStrings.get(S.media_assistant_preview_kick, displayName)
                        } else {
                            AppStrings.get(S.media_assistant_preview_kick_reason, displayName, safe(reason))
                        }
                        Action(Tool.Moderation, preview, args = norm)
                    }
                }
            }
            else -> error("moderation unavailable")
        }
    }

    private fun prepareUpdatePreferences(args: JSONObject): Action {
        onlyKeys(
            args,
            "enable_microphone_on_join", "enable_camera_on_join", "mirror_mode",
            "camera_video_codec", "screen_share_resolution", "screen_share_fps",
            "all_meetings_e2ee", "quick_meetings_e2ee", "theme", "audio_route",
            "keep_screen_on", "prefer_front_camera", "share_privacy_shield",
            "copilot_auto_captions", "copilot_translate", "copilot_auto_minutes",
        )
        val norm = JSONObject()
        val lines = ArrayList<String>()
        fun stateWord(enabled: Boolean): String =
            AppStrings.get(if (enabled) S.media_assistant_state_on else S.media_assistant_state_off)

        fun boolPref(key: String, labelRes: com.cohavora.core.model.AppStringRef) {
            if (!args.has(key) || args.isNull(key)) return
            val v = boolArg(args, key)
            norm.put(key, v)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(labelRes), stateWord(v)))
        }
        boolPref("enable_microphone_on_join", S.media_assistant_pref_mic_on_join)
        boolPref("enable_camera_on_join", S.media_assistant_pref_cam_on_join)
        boolPref("keep_screen_on", S.media_assistant_pref_keep_screen_on)
        boolPref("prefer_front_camera", S.media_assistant_pref_prefer_front_cam)
        boolPref("share_privacy_shield", S.media_assistant_pref_share_privacy_shield)
        boolPref("copilot_auto_captions", S.media_assistant_pref_auto_captions)
        boolPref("copilot_translate", S.media_assistant_pref_translate_captions)
        boolPref("copilot_auto_minutes", S.media_assistant_pref_auto_minutes)
        if (args.has("all_meetings_e2ee") && !args.isNull("all_meetings_e2ee")) {
            val v = boolArg(args, "all_meetings_e2ee")
            norm.put("e2ee_default", v)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_e2ee_default), stateWord(v)))
        } else if (args.has("quick_meetings_e2ee") && !args.isNull("quick_meetings_e2ee")) {
            val v = boolArg(args, "quick_meetings_e2ee")
            norm.put("e2ee_default", v)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_e2ee_default), stateWord(v)))
        }
        if (args.has("mirror_mode") && !args.isNull("mirror_mode")) {
            val raw = (args.opt("mirror_mode") as? String ?: error("invalid mirror_mode")).trim().lowercase(Locale.ROOT)
            val mirror = when (raw) {
                "off", "none" -> false
                "local_only", "local", "local_and_remote", "all", "both" -> true
                else -> error("invalid mirror_mode")
            }
            norm.put("cam_mirror", mirror)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_cam_mirror), stateWord(mirror)))
        }
        if (args.has("camera_video_codec") && !args.isNull("camera_video_codec")) {
            val raw = (args.opt("camera_video_codec") as? String ?: error("invalid codec")).trim().lowercase(Locale.ROOT)
            val mapped = when (raw) {
                "auto", "h264", "h.264", "avc" -> "H264Hardware"
                "h265", "h.265", "hevc" -> "HevcPowerSave"
                "av1" -> "Av1Fallback"
                else -> error("unsupported codec")
            }
            norm.put("codec_preference", mapped)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_video_codec), raw))
        }
        if (args.has("screen_share_resolution") || args.has("screen_share_fps")) {
            val res = (args.opt("screen_share_resolution") as? String)?.trim()?.lowercase(Locale.ROOT)
            val fps = if (args.has("screen_share_fps")) parseExactLong(args.opt("screen_share_fps"))?.toInt() else null
            val mode = when {
                res == "1080p" && (fps == null || fps == 30) -> ShareQualityMode.Smooth
                res == "1440p" && (fps == null || fps == 20) -> ShareQualityMode.Clarity
                res == null && fps == 30 -> ShareQualityMode.Smooth
                res == null && fps == 20 -> ShareQualityMode.Clarity
                else -> error("unsupported share preset")
            }
            norm.put("share_quality_mode", mode.name)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_share_quality), mode.label))
        }
        if (args.has("theme") && !args.isNull("theme")) {
            val raw = (args.opt("theme") as? String ?: error("invalid theme")).trim().lowercase(Locale.ROOT)
            val mapped = when (raw) {
                "dark", "obsidian" -> "obsidian"
                "teal" -> "teal"
                "light", "business_light" -> "business_light"
                else -> error("unsupported theme")
            }
            norm.put("appearance_mode", mapped)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_theme), raw))
        }
        if (args.has("audio_route") && !args.isNull("audio_route")) {
            val raw = (args.opt("audio_route") as? String ?: error("invalid audio_route")).trim().lowercase(Locale.ROOT)
            val mapped = when (raw) {
                "speaker" -> "Speaker"
                "bluetooth", "bluetooth_sco" -> "BluetoothSco"
                "earpiece" -> "Earpiece"
                "system", "system_default" -> "SystemDefault"
                else -> error("unsupported audio_route")
            }
            norm.put("audio_route", mapped)
            lines.add(AppStrings.get(S.media_assistant_pref_change, AppStrings.get(S.media_assistant_pref_audio_route), raw))
        }
        require(lines.isNotEmpty())
        return Action(
            Tool.UpdatePreferences,
            AppStrings.get(S.media_assistant_preview_update_prefs, lines.joinToString("\n")),
            args = norm,
        )
    }

    private fun prepareSetJoinMediaPreferences(
        args: JSONObject,
        context: MeetingAssistantReadContext,
    ): Action {
        onlyKeys(
            args,
            "enable_microphone_on_join",
            "enable_camera_on_join",
            "cam_mirror",
            "mirror_mode",
            "prefer_front_camera",
        )
        val hasCamMirror = args.has("cam_mirror") && !args.isNull("cam_mirror")
        val hasMirrorMode = args.has("mirror_mode") && !args.isNull("mirror_mode")
        require(!(hasCamMirror && hasMirrorMode))
        val cur = context.preferences
        val norm = JSONObject()
        val lines = ArrayList<String>()
        val onLabel = AppStrings.get(S.media_assistant_state_on)
        val offLabel = AppStrings.get(S.media_assistant_state_off)
        val offMutedLabel = AppStrings.get(S.media_assistant_state_off_muted)
        if (args.has("enable_microphone_on_join") && !args.isNull("enable_microphone_on_join")) {
            val v = boolArg(args, "enable_microphone_on_join")
            norm.put("enable_microphone_on_join", v)
            lines.add(
                AppStrings.get(
                    S.media_assistant_pref_transition,
                    AppStrings.get(S.media_assistant_join_pref_mic),
                    if (cur.autoMicOnJoin) onLabel else offMutedLabel,
                    if (v) onLabel else offMutedLabel,
                ),
            )
        }
        if (args.has("enable_camera_on_join") && !args.isNull("enable_camera_on_join")) {
            val v = boolArg(args, "enable_camera_on_join")
            norm.put("enable_camera_on_join", v)
            lines.add(
                AppStrings.get(
                    S.media_assistant_pref_transition,
                    AppStrings.get(S.media_assistant_join_pref_cam),
                    if (cur.autoCamOnJoin) onLabel else offLabel,
                    if (v) onLabel else offLabel,
                ),
            )
        }
        if (hasCamMirror) {
            val v = boolArg(args, "cam_mirror")
            norm.put("cam_mirror", v)
            lines.add(
                AppStrings.get(
                    S.media_assistant_pref_transition,
                    AppStrings.get(S.media_assistant_pref_cam_mirror),
                    if (cur.camMirror) onLabel else offLabel,
                    if (v) onLabel else offLabel,
                ),
            )
        }
        if (hasMirrorMode) {
            val raw = (args.opt("mirror_mode") as? String ?: error("invalid mirror_mode")).trim().lowercase(Locale.ROOT)
            val mirror = when (raw) {
                "off", "none" -> false
                "local_only", "local", "local_and_remote", "all", "both" -> true
                else -> error("invalid mirror_mode")
            }
            norm.put("cam_mirror", mirror)
            lines.add(
                AppStrings.get(
                    S.media_assistant_pref_transition,
                    AppStrings.get(S.media_assistant_pref_cam_mirror),
                    if (cur.camMirror) onLabel else offLabel,
                    if (mirror) onLabel else offLabel,
                ),
            )
        }
        if (args.has("prefer_front_camera") && !args.isNull("prefer_front_camera")) {
            val v = boolArg(args, "prefer_front_camera")
            norm.put("prefer_front_camera", v)
            lines.add(
                AppStrings.get(
                    S.media_assistant_pref_transition,
                    AppStrings.get(S.media_assistant_pref_prefer_front_cam),
                    if (cur.preferFrontCamera) onLabel else offLabel,
                    if (v) onLabel else offLabel,
                ),
            )
        }
        require(lines.isNotEmpty())
        return Action(
            Tool.SetJoinMediaPreferences,
            AppStrings.get(S.media_assistant_preview_set_join_prefs, lines.joinToString("\n")),
            args = norm,
        )
    }

    private fun prepareControlAppUpdate(
        args: JSONObject,
        state: MeetingRoomUiState,
        context: MeetingAssistantReadContext,
        inMeeting: Boolean,
    ): Action {
        onlyKeys(args, "action")
        val act = cleanTextArg(args, "action", 16).lowercase(Locale.ROOT)
        require(act == "download" || act == "install" || act == "cancel")
        if (!context.appUpdate.supported) {
            throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_update_unsupported))
        }
        if (act == "install" && (inMeeting || state.hasActiveMeeting)) {
            throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_install_in_meeting))
        }
        val availVer = context.appUpdate.availableVersion?.takeIf { it.isNotBlank() }?.let(::safe)
        val preview = when (act) {
            "download" -> if (availVer != null) {
                AppStrings.get(S.media_assistant_preview_update_download_ver, availVer)
            } else {
                AppStrings.get(S.media_assistant_preview_update_download)
            }
            "install" -> if (availVer != null) {
                AppStrings.get(S.media_assistant_preview_update_install_ver, availVer)
            } else {
                AppStrings.get(S.media_assistant_preview_update_install)
            }
            else -> AppStrings.get(S.media_assistant_preview_update_cancel)
        }
        return Action(Tool.ControlAppUpdate, preview, args = JSONObject().put("action", act))
    }

    private fun prepareJoinOrStartMeeting(
        args: JSONObject,
        state: MeetingRoomUiState,
        context: MeetingAssistantReadContext,
        inMeeting: Boolean,
    ): Action {
        if (inMeeting || state.hasActiveMeeting) {
            throw AssistantPolicyException(AppStrings.get(S.media_assistant_err_already_in_meeting))
        }
        onlyKeys(
            args,
            "mode",
            "meeting_id",
            "password",
            "display_name",
            "title",
            "duration_minutes",
            "enable_microphone_on_join",
            "enable_camera_on_join",
        )
        val mode = cleanTextArg(args, "mode", 24).lowercase(Locale.ROOT)
        val norm = JSONObject().put("mode", mode)
        val lines = ArrayList<String>()

        if (args.has("display_name") && !args.isNull("display_name")) {
            val display = cleanTextArg(args, "display_name", 64)
            if (display.isNotEmpty()) norm.put("display_name", display)
        }
        if (args.has("enable_microphone_on_join") && !args.isNull("enable_microphone_on_join")) {
            val mic = boolArg(args, "enable_microphone_on_join")
            norm.put("enable_microphone_on_join", mic)
            lines.add(
                AppStrings.get(
                    S.media_assistant_join_mic_line,
                    AppStrings.get(if (mic) S.media_assistant_state_on else S.media_assistant_state_muted),
                ),
            )
        }
        if (args.has("enable_camera_on_join") && !args.isNull("enable_camera_on_join")) {
            val cam = boolArg(args, "enable_camera_on_join")
            norm.put("enable_camera_on_join", cam)
            lines.add(
                AppStrings.get(
                    S.media_assistant_join_cam_line,
                    AppStrings.get(if (cam) S.media_assistant_state_on else S.media_assistant_state_off),
                ),
            )
        }

        return when (mode) {
            "join" -> {
                require(!args.has("duration_minutes") || args.isNull("duration_minutes"))
                val meetingId = normalizeMeetingId(cleanTextArg(args, "meeting_id", 64))
                require(meetingId.isNotEmpty())
                norm.put("meeting_id", meetingId)
                val headerLines = mutableListOf(
                    AppStrings.get(S.media_assistant_preview_join_header),
                    AppStrings.get(S.media_assistant_field_meeting_id, safe(meetingId)),
                )
                if (args.has("title") && !args.isNull("title")) {
                    val title = cleanTextArg(args, "title", 128)
                    if (title.isNotEmpty()) {
                        norm.put("title", title)
                        headerLines.add(AppStrings.get(S.media_assistant_field_title, safe(title)))
                    }
                }
                if (args.has("password") && !args.isNull("password")) {
                    val pwd = cleanTextArg(args, "password", 64)
                    if (pwd.isNotEmpty()) {
                        norm.put("password", pwd)
                        headerLines.add(AppStrings.get(S.media_assistant_field_password_provided))
                    }
                }
                headerLines.addAll(lines)
                Action(Tool.JoinOrStartMeeting, headerLines.joinToString("\n"), args = norm)
            }
            "quick_meeting" -> {
                require(!args.has("meeting_id") || args.isNull("meeting_id"))
                require(!args.has("password") || args.isNull("password"))
                val rawTitle = if (args.has("title") && !args.isNull("title")) cleanTextArg(args, "title", 128) else ""
                val effectiveTitle = rawTitle.ifEmpty {
                    val owner = context.accountDisplayName.trim()
                    if (owner.isNotEmpty()) {
                        AppStrings.get(S.media_assistant_quick_meeting_title_named, owner)
                    } else {
                        AppStrings.get(S.media_assistant_quick_meeting_title_default)
                    }
                }
                val mins = if (args.has("duration_minutes") && !args.isNull("duration_minutes")) intArg(args, "duration_minutes") else 60
                require(mins in 15..480)
                norm.put("title", effectiveTitle).put("duration_minutes", mins)
                val headerLines = mutableListOf(
                    AppStrings.get(S.media_assistant_preview_quick_meeting_header),
                    AppStrings.get(S.media_assistant_field_title, safe(effectiveTitle)),
                    AppStrings.get(S.media_assistant_field_duration_mins, mins),
                )
                headerLines.addAll(lines)
                Action(Tool.JoinOrStartMeeting, headerLines.joinToString("\n"), args = norm)
            }
            else -> error("unsupported join_or_start_meeting mode")
        }
    }

    private fun prepareScheduleMeeting(
        args: JSONObject,
        context: MeetingAssistantReadContext,
        isUpdate: Boolean,
    ): Action {
        require(context.accountDirectoryAllowed)
        val allowed = mutableSetOf(
            "title", "start_time", "duration_minutes", "time_zone", "password",
            "repeat_type", "repeat_unit", "repeat_interval", "repeat_days_of_week",
            "repeat_end_time", "repeat_times", "disable_camera_on_join",
            "disable_microphone_on_join", "allow_early_join", "invitee_user_ids",
        )
        if (isUpdate) allowed.add("meeting_id")
        require(args.keys().asSequence().all { it in allowed })

        val norm = JSONObject()
        val lines = ArrayList<String>()
        if (isUpdate) {
            val meetingId = (args.opt("meeting_id") as? String)?.trim().orEmpty()
            require(meetingId.length in 1..64 && meetingId.none { it.isISOControl() })
            norm.put("meeting_id", meetingId)
        }

        val rawTz = (args.opt("time_zone") as? String)?.trim().orEmpty()
        val canonicalTz = resolveTimeZoneId(rawTz)
        if (!isUpdate || rawTz.isNotEmpty()) {
            norm.put("time_zone", canonicalTz)
        }

        val hasTitle = args.has("title") && !args.isNull("title")
        if (isUpdate) {
            if (hasTitle) {
                val title = (args.opt("title") as? String ?: error("missing title")).trim()
                require(title.length in 1..128 && title.none { it.isISOControl() })
                norm.put("title", title)
                lines.add(AppStrings.get(S.media_assistant_field_title, safe(title)))
            }
        } else {
            val rawTitle = if (hasTitle) {
                val provided = (args.opt("title") as? String ?: error("invalid title")).trim()
                require(provided.length <= 128 && provided.none { it.isISOControl() })
                provided
            } else {
                ""
            }
            val effectiveTitle = rawTitle.ifEmpty {
                val owner = context.accountDisplayName.trim()
                if (owner.isNotEmpty()) {
                    AppStrings.get(S.media_assistant_scheduled_meeting_title_named, owner)
                } else {
                    AppStrings.get(S.media_assistant_scheduled_meeting_title_default)
                }
            }
            norm.put("title", effectiveTitle)
            lines.add(AppStrings.get(S.media_assistant_field_title, safe(effectiveTitle)))
        }

        var startSec: Long? = null
        val hasStart = args.has("start_time") && !args.isNull("start_time")
        if (!isUpdate || hasStart) {
            val parsed = parseFlexibleTimestamp(args.opt("start_time"), canonicalTz, 0L)
            startSec = parsed
            norm.put("scheduled_time_seconds", parsed)
            lines.add(AppStrings.get(S.media_assistant_field_start_time, formatLocalTimestamp(parsed, canonicalTz), canonicalTz))
        }

        val hasDuration = args.has("duration_minutes") && !args.isNull("duration_minutes")
        if (!isUpdate || hasDuration) {
            val mins = if (hasDuration) parseExactLong(args.opt("duration_minutes"))?.toInt() ?: error("invalid duration") else 60
            require(mins in 1..10080)
            norm.put("duration_minutes", mins)
            lines.add(AppStrings.get(S.media_assistant_field_duration_mins, mins))
        }

        if (args.has("password") && !args.isNull("password")) {
            val pwd = (args.opt("password") as? String ?: error("invalid password")).trim()
            require(pwd.length <= 64 && pwd.none { it.isISOControl() })
            norm.put("password", pwd)
            lines.add(
                AppStrings.get(
                    if (pwd.isEmpty()) S.media_assistant_field_password_cleared else S.media_assistant_field_password_set,
                ),
            )
        } else if (!isUpdate) {
            lines.add(AppStrings.get(S.media_assistant_field_password_none))
        }

        fun optionalBool(key: String, labelRes: com.cohavora.core.model.AppStringRef) {
            if (!args.has(key) || args.isNull(key)) return
            val v = args.opt(key) as? Boolean ?: error("invalid boolean")
            norm.put(key, v)
            lines.add(
                AppStrings.get(
                    S.media_assistant_field_kv,
                    AppStrings.get(labelRes),
                    AppStrings.get(if (v) S.media_assistant_state_on else S.media_assistant_state_off),
                ),
            )
        }
        optionalBool("disable_camera_on_join", S.media_assistant_sched_disable_cam)
        optionalBool("disable_microphone_on_join", S.media_assistant_sched_mute_on_join)
        optionalBool("allow_early_join", S.media_assistant_sched_allow_early_join)

        if (args.has("invitee_user_ids") && !args.isNull("invitee_user_ids")) {
            val arr = args.opt("invitee_user_ids") as? JSONArray ?: error("invitee_user_ids must be array")
            require(arr.length() <= 100)
            val ids = LinkedHashSet<String>()
            for (i in 0 until arr.length()) {
                val uid = (arr.opt(i) as? String ?: error("invalid invitee")).trim()
                if (uid.isNotEmpty()) {
                    require(uid.length <= 128 && uid.none { it.isISOControl() })
                    ids.add(uid)
                }
            }
            norm.put("invitee_user_ids", JSONArray(ids.toList()))
            val names = ids.map { uid ->
                context.contacts.firstOrNull { it.userId == uid }?.name?.ifBlank { uid }
                    ?: findOrgMemberName(context, uid) ?: uid
            }
            lines.add(
                if (names.isEmpty()) {
                    AppStrings.get(S.media_assistant_field_invitees_cleared)
                } else {
                    AppStrings.get(
                        S.media_assistant_field_invitees,
                        safe(names.joinToString(AppStrings.get(S.media_assistant_list_separator))),
                    )
                },
            )
        }

        val repeatProvided = listOf("repeat_type", "repeat_unit", "repeat_interval", "repeat_days_of_week", "repeat_end_time", "repeat_times")
            .any { args.has(it) && !args.isNull(it) }
        if (repeatProvided) {
            val repeatNorm = parseRepeatRule(args, startSec ?: 0L, canonicalTz)
            norm.put("repeat_type", repeatNorm.type)
            norm.put("repeat_unit", repeatNorm.unit)
            norm.put("repeat_interval", repeatNorm.interval)
            norm.put("repeat_end_seconds", repeatNorm.endSeconds)
            norm.put("repeat_times", repeatNorm.times)
            norm.put("repeat_days_of_week", JSONArray(repeatNorm.days))
            lines.add(AppStrings.get(S.media_assistant_field_repeat, repeatNorm.summary))
        } else if (!isUpdate) {
            norm.put("repeat_type", "None")
        }

        require(lines.isNotEmpty())
        val tool = if (isUpdate) Tool.UpdateScheduledMeeting else Tool.ScheduleMeeting
        val header = if (isUpdate) {
            AppStrings.get(S.media_assistant_preview_update_scheduled, norm.getString("meeting_id"))
        } else {
            AppStrings.get(S.media_assistant_preview_schedule_new)
        }
        return Action(tool, "$header\n${lines.joinToString("\n")}", args = norm)
    }

    private fun prepareManageContactGroup(
        args: JSONObject,
        context: MeetingAssistantReadContext,
    ): Action {
        require(context.accountDirectoryAllowed)
        onlyKeys(args, "action", "name", "group_id", "current_name", "sort_order")
        val act = cleanTextArg(args, "action", 16).lowercase(Locale.ROOT)
        val norm = JSONObject().put("action", act)
        return when (act) {
            "create" -> {
                val name = cleanTextArg(args, "name", 32)
                require(name.isNotEmpty())
                require(context.groups.none { it.name.trim().equals(name, ignoreCase = true) })
                norm.put("name", name)
                Action(Tool.ManageContactGroup, AppStrings.get(S.media_assistant_preview_group_create, safe(name)), args = norm)
            }
            "rename" -> {
                val newName = cleanTextArg(args, "name", 32)
                require(newName.isNotEmpty())
                val grp = findGroup(
                    context.groups,
                    if (args.has("group_id") && !args.isNull("group_id")) cleanTextArg(args, "group_id", 64) else "",
                    if (args.has("current_name") && !args.isNull("current_name")) cleanTextArg(args, "current_name", 32) else "",
                )
                require(grp.name.trim() != newName)
                require(context.groups.none { it.groupId != grp.groupId && it.name.trim().equals(newName, ignoreCase = true) })
                norm.put("group_id", grp.groupId).put("name", newName).put("old_name", grp.name)
                Action(
                    Tool.ManageContactGroup,
                    AppStrings.get(S.media_assistant_preview_group_rename, safe(grp.name), safe(newName)),
                    args = norm,
                )
            }
            "reorder" -> {
                val lookupName = if (args.has("current_name") && !args.isNull("current_name")) {
                    cleanTextArg(args, "current_name", 32)
                } else if (args.has("name") && !args.isNull("name")) {
                    cleanTextArg(args, "name", 32)
                } else ""
                val grp = findGroup(
                    context.groups,
                    if (args.has("group_id") && !args.isNull("group_id")) cleanTextArg(args, "group_id", 64) else "",
                    lookupName,
                )
                require(args.has("sort_order"))
                val order = intArg(args, "sort_order")
                require(order >= 0)
                norm.put("group_id", grp.groupId).put("name", grp.name).put("sort_order", order)
                Action(
                    Tool.ManageContactGroup,
                    AppStrings.get(S.media_assistant_preview_group_reorder, safe(grp.name), order),
                    args = norm,
                )
            }
            "delete" -> {
                val lookupName = if (args.has("current_name") && !args.isNull("current_name")) {
                    cleanTextArg(args, "current_name", 32)
                } else if (args.has("name") && !args.isNull("name")) {
                    cleanTextArg(args, "name", 32)
                } else ""
                val grp = findGroup(
                    context.groups,
                    if (args.has("group_id") && !args.isNull("group_id")) cleanTextArg(args, "group_id", 64) else "",
                    lookupName,
                )
                norm.put("group_id", grp.groupId).put("name", grp.name)
                Action(
                    Tool.ManageContactGroup,
                    AppStrings.get(S.media_assistant_preview_group_delete, safe(grp.name)),
                    args = norm,
                )
            }
            else -> error("unsupported group action")
        }
    }

    private fun prepareUpdateContactRelation(
        args: JSONObject,
        context: MeetingAssistantReadContext,
    ): Action {
        require(context.accountDirectoryAllowed)
        onlyKeys(
            args,
            "target_user_id", "action", "is_favorite", "remark", "is_blocked",
            "group_ids", "group_names", "add_group_ids", "add_group_names",
            "remove_group_ids", "remove_group_names",
        )
        val targetId = cleanTextArg(args, "target_user_id", 128)
        require(targetId.isNotEmpty() && targetId != context.accountUserId)
        val act = if (args.has("action") && !args.isNull("action")) cleanTextArg(args, "action", 16).lowercase(Locale.ROOT) else "update"
        val existing = context.contacts.firstOrNull { it.userId == targetId }
        val displayName = safe(existing?.name?.ifBlank { targetId } ?: findOrgMemberName(context, targetId) ?: targetId)

        if (act == "remove") {
            require(existing != null)
            return Action(
                Tool.UpdateContactRelation,
                AppStrings.get(S.media_assistant_preview_contact_remove, displayName),
                args = JSONObject().put("action", "remove").put("target_user_id", targetId).put("display_name", displayName),
            )
        }
        require(act == "update")

        val norm = JSONObject().put("action", "update").put("target_user_id", targetId).put("display_name", displayName)
        val changes = ArrayList<String>()
        if (args.has("is_favorite") && !args.isNull("is_favorite")) {
            val fav = boolArg(args, "is_favorite")
            norm.put("is_favorite", fav)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_contact_field_favorite),
                    AppStrings.get(if (fav) S.media_assistant_state_yes else S.media_assistant_state_no),
                ),
            )
        }
        if (args.has("remark") && !args.isNull("remark")) {
            val remark = cleanTextArg(args, "remark", 64)
            norm.put("remark", remark)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_contact_field_remark),
                    if (remark.isEmpty()) AppStrings.get(S.media_assistant_state_cleared) else safe(remark),
                ),
            )
        }
        if (args.has("is_blocked") && !args.isNull("is_blocked")) {
            val blocked = boolArg(args, "is_blocked")
            norm.put("is_blocked", blocked)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_contact_field_blocked),
                    AppStrings.get(if (blocked) S.media_assistant_state_blocked else S.media_assistant_state_unblocked),
                ),
            )
        }

        val hasReplace = (args.has("group_ids") && !args.isNull("group_ids")) || (args.has("group_names") && !args.isNull("group_names"))
        val hasDelta = listOf("add_group_ids", "add_group_names", "remove_group_ids", "remove_group_names")
            .any { args.has(it) && !args.isNull(it) }
        require(!(hasReplace && hasDelta))

        fun resolveGroupArray(key: String, byName: Boolean): List<String> {
            val arr = args.opt(key) as? JSONArray ?: error("invalid group array")
            val out = ArrayList<String>()
            for (i in 0 until arr.length()) {
                val token = (arr.opt(i) as? String ?: error("invalid group token")).trim()
                if (token.isEmpty()) continue
                val grp = findGroup(context.groups, if (byName) "" else token, if (byName) token else "")
                if (grp.groupId !in out) out.add(grp.groupId)
            }
            return out
        }

        if (hasReplace || hasDelta) {
            val next = LinkedHashSet<String>()
            if (hasReplace) {
                if (args.has("group_ids") && !args.isNull("group_ids")) next.addAll(resolveGroupArray("group_ids", false))
                if (args.has("group_names") && !args.isNull("group_names")) next.addAll(resolveGroupArray("group_names", true))
            } else {
                existing?.groupIds?.filter { it.isNotBlank() }?.let { next.addAll(it) }
                if (args.has("add_group_ids") && !args.isNull("add_group_ids")) next.addAll(resolveGroupArray("add_group_ids", false))
                if (args.has("add_group_names") && !args.isNull("add_group_names")) next.addAll(resolveGroupArray("add_group_names", true))
                if (args.has("remove_group_ids") && !args.isNull("remove_group_ids")) next.removeAll(resolveGroupArray("remove_group_ids", false).toSet())
                if (args.has("remove_group_names") && !args.isNull("remove_group_names")) next.removeAll(resolveGroupArray("remove_group_names", true).toSet())
            }
            val groupNameMap = context.groups.associate { it.groupId to it.name }
            norm.put("group_ids", JSONArray(next.toList()))
            val labels = next.map { groupNameMap[it] ?: it }
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_contact_field_groups),
                    if (labels.isEmpty()) {
                        AppStrings.get(S.media_assistant_state_none)
                    } else {
                        safe(labels.joinToString(AppStrings.get(S.media_assistant_list_separator)))
                    },
                ),
            )
        }

        require(changes.isNotEmpty())
        return Action(
            Tool.UpdateContactRelation,
            AppStrings.get(S.media_assistant_preview_contact_update, displayName, changes.joinToString("\n")),
            args = norm,
        )
    }

    private fun prepareManageContactRequest(
        args: JSONObject,
        context: MeetingAssistantReadContext,
    ): Action {
        require(context.accountDirectoryAllowed)
        onlyKeys(args, "action", "target_user_id", "account_or_keyword", "greeting", "request_id", "from_user_id")
        val act = cleanTextArg(args, "action", 16).lowercase(Locale.ROOT)
        val norm = JSONObject().put("action", act)
        return when (act) {
            "send" -> {
                val targetId = if (args.has("target_user_id") && !args.isNull("target_user_id")) cleanTextArg(args, "target_user_id", 128) else ""
                val keyword = if (args.has("account_or_keyword") && !args.isNull("account_or_keyword")) cleanTextArg(args, "account_or_keyword", 128) else ""
                val greeting = if (args.has("greeting") && !args.isNull("greeting")) cleanTextArg(args, "greeting", 120) else ""
                require(targetId.isNotEmpty() || keyword.isNotEmpty())
                if (greeting.isNotEmpty()) norm.put("greeting", greeting)
                if (targetId.isNotEmpty()) {
                    require(targetId != context.accountUserId)
                    require(context.contacts.none { it.userId == targetId })
                    val name = safe(findOrgMemberName(context, targetId) ?: targetId)
                    norm.put("target_user_id", targetId).put("display_name", name)
                    val preview = if (greeting.isEmpty()) {
                        AppStrings.get(S.media_assistant_preview_req_send_user, name)
                    } else {
                        AppStrings.get(S.media_assistant_preview_req_send_user_greeting, name, safe(greeting))
                    }
                    Action(Tool.ManageContactRequest, preview, args = norm)
                } else {
                    norm.put("account_or_keyword", keyword)
                    val preview = if (greeting.isEmpty()) {
                        AppStrings.get(S.media_assistant_preview_req_send_keyword, safe(keyword))
                    } else {
                        AppStrings.get(S.media_assistant_preview_req_send_keyword_greeting, safe(keyword), safe(greeting))
                    }
                    Action(Tool.ManageContactRequest, preview, args = norm)
                }
            }
            "accept", "reject" -> {
                val reqId = if (args.has("request_id") && !args.isNull("request_id")) cleanTextArg(args, "request_id", 128) else ""
                val fromId = if (args.has("from_user_id") && !args.isNull("from_user_id")) cleanTextArg(args, "from_user_id", 128) else ""
                require(reqId.isNotEmpty() || fromId.isNotEmpty())
                val matched = context.contactRequests.firstOrNull { req ->
                    !req.accepted && (if (reqId.isNotEmpty()) req.requestId == reqId else req.fromUserId == fromId)
                } ?: error("pending contact request not found")
                val peerName = safe(matched.name.ifBlank { matched.fromUserId.ifBlank { matched.requestId } })
                norm.put("request_id", matched.requestId).put("peer_name", peerName)
                val preview = AppStrings.get(
                    if (act == "accept") S.media_assistant_preview_req_accept else S.media_assistant_preview_req_reject,
                    peerName,
                )
                Action(Tool.ManageContactRequest, preview, value = act == "accept", args = norm)
            }
            else -> error("unsupported contact request action")
        }
    }

    private fun prepareUpdateMyProfile(
        args: JSONObject,
        context: MeetingAssistantReadContext,
    ): Action {
        require(context.accountDirectoryAllowed)
        require(!args.has("employee_no") && !args.has("employeeNo") && !args.has("job_title") && !args.has("jobTitle"))
        onlyKeys(args, "nickname", "email", "phone", "signature", "bio")
        val norm = JSONObject()
        val changes = ArrayList<String>()
        if (args.has("nickname") && !args.isNull("nickname")) {
            val nick = cleanTextArg(args, "nickname", 64)
            require(nick.isNotEmpty())
            norm.put("nickname", nick)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_profile_nickname),
                    safe(nick),
                ),
            )
        }
        if (args.has("email") && !args.isNull("email")) {
            val email = cleanTextArg(args, "email", 128)
            norm.put("email", email)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_profile_email),
                    if (email.isEmpty()) AppStrings.get(S.media_assistant_state_cleared) else safe(email),
                ),
            )
        }
        if (args.has("phone") && !args.isNull("phone")) {
            val phone = cleanTextArg(args, "phone", 32)
            norm.put("phone", phone)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_profile_phone),
                    if (phone.isEmpty()) AppStrings.get(S.media_assistant_state_cleared) else safe(phone),
                ),
            )
        }
        val sigKey = when {
            args.has("signature") && !args.isNull("signature") -> "signature"
            args.has("bio") && !args.isNull("bio") -> "bio"
            else -> null
        }
        if (sigKey != null) {
            val sig = cleanTextArg(args, sigKey, 128)
            norm.put("signature", sig)
            changes.add(
                AppStrings.get(
                    S.media_assistant_pref_change,
                    AppStrings.get(S.media_assistant_profile_signature),
                    if (sig.isEmpty()) AppStrings.get(S.media_assistant_state_cleared) else safe(sig),
                ),
            )
        }
        require(changes.isNotEmpty())
        return Action(
            Tool.UpdateMyProfile,
            AppStrings.get(S.media_assistant_preview_profile_update, changes.joinToString("\n")),
            args = norm,
        )
    }

    fun read(
        call: Invocation,
        state: MeetingRoomUiState,
        host: Boolean,
        context: MeetingAssistantReadContext,
        inMeeting: Boolean = true,
        allowInMeetingTools: Boolean = inMeeting,
    ): JSONObject {
        require(call.tool.isAvailableIn(inMeeting, allowInMeetingTools) && !call.tool.write && (!call.tool.account || context.accountDirectoryAllowed))
        val args = call.arguments
        fun only(vararg keys: String) = require(args.keys().asSequence().all { it in keys })
        fun limit(default: Int, vararg others: String): Int {
            only("limit", *others)
            if (!args.has("limit")) return default
            return (parseExactLong(args.opt("limit"))?.toInt() ?: error("invalid limit")).coerceIn(1, 50)
        }
        fun optionalString(key: String) = if (args.has(key) && !args.isNull(key)) {
            (args.opt(key) as? String ?: error("invalid string")).take(128).trim()
        } else ""
        fun optionalFlag(key: String, default: Boolean) =
            if (args.has(key) && !args.isNull(key)) args.opt(key) as? Boolean ?: error("invalid boolean") else default
        if (!call.tool.account && call.tool !in setOf(Tool.Chat, Tool.Transcript)) require(args.length() == 0)
        return when (call.tool) {
            Tool.Overview -> JSONObject().put("meetingId", safe(state.meetingId))
                .put("meetingName", safe(state.meetingTitle)).put("encryptedMeeting", state.e2eeEnabled)
                .put("participantCount", state.participants.size).put("micMuted", !state.micEnabled)
                .put("cameraEnabled", state.camEnabled).put("screenSharing", state.activeScreenShareTrackKey != null)
                .put("isHost", host)
            Tool.Participants -> {
                val people = state.participants.filterNot { it.identity.startsWith("lk-agent-") }
                JSONObject().put("totalCount", people.size).put("truncated", people.size > 50)
                    .put("participants", JSONArray(people.take(50).map {
                        JSONObject().put("userId", safe(it.identity)).put("name", safe(it.displayName))
                            .put("isLocal", it.isLocal).put("micMuted", it.audioMuted)
                            .put("cameraEnabled", it.cameraEnabled).put("speaking", it.speaking)
                    }))
            }
            Tool.Chat -> {
                val publicText = state.chatMessages.filter { !it.isPrivate && it.kind == ChatMessageKind.Text }
                JSONObject().put("totalCount", publicText.size).put("messages", JSONArray(publicText.takeLast(limit(20)).map {
                    JSONObject().put("sender", safe(it.senderName)).put("isLocal", it.isMine)
                        .put("text", safe(it.content)).put("time", safe(it.timeLabel))
                }))
            }
            Tool.Transcript -> JSONObject().put("totalCount", state.captions.size)
                .put("transcripts", JSONArray(state.captions.takeLast(limit(30)).map {
                    JSONObject().put("speaker", safe(it.speakerName)).put("speakerId", safe(it.speakerIdentity))
                        .put("isLocal", it.isLocalSpeaker).put("isFinal", it.isFinal)
                        .put("language", safe(it.language)).put("text", safe(it.text)).apply {
                            if (it.translatedText.isNotBlank()) put("translatedText", safe(it.translatedText))
                        }
                }))
            Tool.Telemetry -> JSONObject().put("available", state.qosMetrics.available).apply {
                val metrics = state.qosMetrics
                if (metrics.available) put("snapshot", JSONObject().put("rttMs", metrics.rttMs)
                    .put("packetLossPercent", metrics.packetLossPercent).put("uplinkKbps", metrics.uplinkKbps)
                    .put("downlinkKbps", metrics.downlinkKbps))
            }
            Tool.Preferences -> context.preferences.let {
                JSONObject().put("appearance", it.appearanceMode.key).put("audioRoute", it.audioRoute.name)
                    .put("videoCodec", it.codecPreference.name).put("keepScreenOn", it.keepScreenOn)
                    .put("sharePrivacyShield", it.sharePrivacyShield).put("shareQualityMode", it.shareQualityMode.name)
                    .put("e2eeDefault", it.e2eeDefault).put("autoMicOnJoin", it.autoMicOnJoin)
                    .put("autoCamOnJoin", it.autoCamOnJoin).put("camMirror", it.camMirror)
                    .put("preferFrontCamera", it.preferFrontCamera)
                    .put("copilotAutoCaptions", it.copilotAutoCaptions)
                    .put("copilotTranslate", it.copilotTranslate)
                    .put("copilotAutoMinutes", it.copilotAutoMinutes)
            }
            Tool.JoinPreferences -> context.preferences.let {
                JSONObject().put("autoMicOnJoin", it.autoMicOnJoin).put("autoCamOnJoin", it.autoCamOnJoin)
                    .put("enableMicrophoneOnJoin", it.autoMicOnJoin).put("defaultMutedOnJoin", !it.autoMicOnJoin)
                    .put("enableCameraOnJoin", it.autoCamOnJoin)
                    .put("preferFrontCamera", it.preferFrontCamera).put("camMirror", it.camMirror)
            }
            Tool.ListMediaDevices -> {
                val snap = context.mediaDevices
                val cameras = JSONArray(snap.cameras.map { cam ->
                    JSONObject()
                        .put("id", safe(cam.id))
                        .put("name", safe(cam.name))
                        .put("isDefault", cam.isDefault)
                        .apply { if (cam.kind.isNotBlank()) put("facing", safe(cam.kind)) }
                })
                val microphones = JSONArray(snap.microphones.map { mic ->
                    JSONObject()
                        .put("id", safe(mic.id))
                        .put("name", safe(mic.name))
                        .put("isDefault", mic.isDefault)
                        .apply { if (mic.kind.isNotBlank()) put("type", safe(mic.kind)) }
                })
                val speakers = JSONArray(snap.speakers.map { spk ->
                    JSONObject()
                        .put("id", safe(spk.id))
                        .put("name", safe(spk.name))
                        .put("isDefault", spk.isDefault)
                        .apply { if (spk.kind.isNotBlank()) put("type", safe(spk.kind)) }
                })
                JSONObject()
                    .put("cameras", cameras)
                    .put("microphones", microphones)
                    .put("speakers", speakers)
                    .put("selectedCameraDeviceId", safe(snap.selectedCameraDeviceId))
                    .put("selectedMicrophoneDeviceId", safe(snap.selectedMicrophoneDeviceId))
                    .put("selectedSpeakerDeviceId", safe(snap.selectedSpeakerDeviceId))
                    .put("preferFrontCamera", context.preferences.preferFrontCamera)
                    .put("audioRoute", context.preferences.audioRoute.name)
                    .put("activeAudioRoute", safe(snap.activeAudioRoute.ifBlank { context.preferences.audioRoute.label }))
            }
            Tool.GetAppUpdateStatus -> formatAppUpdateStatus(context.appUpdate, includeOk = false)
            Tool.CheckForUpdates -> formatAppUpdateStatus(context.appUpdate, includeOk = true)
            Tool.Meetings -> JSONObject().put("meetings", JSONArray(context.meetings.take(limit(20)).map(::meeting)))
            Tool.Meeting -> {
                only("meeting_id")
                val id = optionalString("meeting_id")
                require(id.isNotEmpty())
                val item = context.meetings.firstOrNull { it.id == id || it.meetingCode == id }
                JSONObject().put("found", item != null).put("meeting", item?.let(::meeting) ?: JSONObject.NULL)
            }
            Tool.Contacts -> {
                val max = limit(20, "query", "favorites_only", "group_id", "group_name", "dept_id")
                val query = optionalString("query")
                val rawGroupId = optionalString("group_id")
                val rawGroupName = optionalString("group_name")
                val deptId = optionalString("dept_id")
                val favorites = optionalFlag("favorites_only", false)
                val resolvedGroupId = when {
                    rawGroupId.isNotEmpty() -> rawGroupId
                    rawGroupName.isNotEmpty() -> context.groups.firstOrNull {
                        it.name.trim().equals(rawGroupName, ignoreCase = true)
                    }?.groupId ?: "__missing__"
                    else -> ""
                }
                val restricted = deptId.isNotEmpty() && deptId in context.restrictedDeptIds
                val pool = when {
                    restricted -> emptyList()
                    deptId.isNotEmpty() && !favorites && resolvedGroupId.isEmpty() -> context.deptMembers[deptId].orEmpty()
                    else -> context.contacts
                }
                val contacts = pool.asSequence()
                    .filter {
                        query.isEmpty() || it.name.contains(query, true) || it.department.contains(query, true) ||
                            it.remark.contains(query, true) || it.email.contains(query, true) ||
                            it.account.contains(query, true) || it.phone.contains(query, true) ||
                            it.title.contains(query, true) || it.userId.contains(query, true)
                    }
                    .filter { (resolvedGroupId.isEmpty() || resolvedGroupId in it.groupIds) && (!favorites || it.starred) }
                    .take(max).map {
                        JSONObject().put("userId", safe(it.userId)).put("name", safe(it.name))
                            .put("department", safe(it.department)).put("presence", it.status.wire)
                            .put("isFavorite", it.starred).apply {
                                if (it.remark.isNotBlank()) put("remark", safe(it.remark))
                                if (it.account.isNotBlank()) put("account", safe(it.account))
                                if (it.email.isNotBlank()) put("email", safe(it.email))
                            }
                    }.toList()
                JSONObject().put("contacts", JSONArray(contacts)).apply {
                    if (restricted) put("membersRestricted", true)
                }
            }
            Tool.Groups -> {
                only("include_members")
                val includeMembers = optionalFlag("include_members", true)
                JSONObject().put("groups", JSONArray(context.groups.take(20).map { group ->
                    JSONObject().put("groupId", safe(group.groupId)).put("name", safe(group.name))
                        .put("sortOrder", group.sortOrder).apply {
                            if (includeMembers) put("members", JSONArray(context.contacts.asSequence()
                                .filter { group.groupId in it.groupIds }.take(15)
                                .map { JSONObject().put("userId", safe(it.userId)).put("name", safe(it.name)) }.toList()))
                        }
                }))
            }
            Tool.OrgDepartments -> {
                only("dept_id", "dept_name")
                val deptId = optionalString("dept_id")
                val deptName = optionalString("dept_name")
                val selected = when {
                    deptId.isNotEmpty() -> context.orgDepartments.firstOrNull { it.deptId == deptId }
                    deptName.isNotEmpty() -> context.orgDepartments.firstOrNull {
                        it.name.trim().equals(deptName, ignoreCase = true)
                    }
                    else -> null
                }
                val targetDeptId = selected?.deptId ?: deptId
                JSONObject().put("hasOrganization", context.orgDepartments.isNotEmpty())
                    .put("count", context.orgDepartments.size)
                    .put("departments", JSONArray(context.orgDepartments.take(50).map { d ->
                        JSONObject().put("deptId", safe(d.deptId)).put("parentId", safe(d.parentId))
                            .put("name", safe(d.name)).put("sortOrder", d.sortOrder)
                            .put("membersRestricted", d.deptId in context.restrictedDeptIds)
                            .put("cachedMemberCount", context.deptMembers[d.deptId]?.size ?: 0)
                    })).apply {
                        if (targetDeptId.isNotEmpty()) {
                            val restricted = targetDeptId in context.restrictedDeptIds
                            put("membersRestricted", restricted)
                            val members = if (restricted) emptyList() else context.deptMembers[targetDeptId].orEmpty().take(50)
                            put("members", JSONArray(members.map { m ->
                                JSONObject().put("userId", safe(m.userId)).put("displayName", safe(m.name))
                                    .put("jobTitle", safe(m.title)).put("presence", m.status.wire)
                            }))
                        }
                    }
            }
            Tool.ContactRequests -> {
                only("status", "direction")
                val statusFilter = optionalString("status").lowercase(Locale.ROOT).ifEmpty { "all" }
                val dirFilter = optionalString("direction").lowercase(Locale.ROOT).ifEmpty { "all" }
                val items = context.contactRequests.asSequence()
                    .filter { dirFilter == "all" || dirFilter == "incoming" }
                    .filter {
                        val st = if (it.accepted) "accepted" else "pending"
                        statusFilter == "all" || statusFilter == st
                    }
                    .take(50)
                    .map { r ->
                        JSONObject().put("requestId", safe(r.requestId))
                            .put("direction", "incoming")
                            .put("status", if (r.accepted) "accepted" else "pending")
                            .put("fromUserId", safe(r.fromUserId))
                            .put("peerName", safe(r.name))
                            .put("greeting", safe(r.greeting))
                    }.toList()
                JSONObject().put("totalCount", items.size).put("requests", JSONArray(items))
            }
            Tool.MyProfile -> {
                only("refresh")
                optionalFlag("refresh", false)
                val prof = context.userProfile
                val nick = prof.nickname.ifBlank { context.accountDisplayName }
                JSONObject().put("userId", safe(prof.userId.ifBlank { context.accountUserId }))
                    .put("account", safe(prof.account))
                    .put("nickname", safe(nick))
                    .put("email", safe(prof.email))
                    .put("phone", safe(prof.phone))
                    .put("signature", safe(prof.signature))
                    .put("jobTitle", safe(prof.jobTitle))
                    .put("departments", JSONArray(prof.departmentNames.map(::safe)))
                    .put("editRules", JSONObject()
                        .put("editableFields", JSONArray(listOf("nickname", "email", "phone", "signature")))
                        .put("employeeNoEditable", false)
                        .put("jobTitleEditableBySelf", false))
            }
            else -> error("unknown reader")
        }
    }

    private data class RepeatRuleSpec(
        val type: String,
        val unit: String,
        val interval: Int,
        val endSeconds: Long,
        val times: Int,
        val days: List<Int>,
        val summary: String,
    )

    private fun parseRepeatRule(args: JSONObject, startSeconds: Long, timeZoneId: String): RepeatRuleSpec {
        val rawType = (args.opt("repeat_type") as? String)?.trim()?.lowercase(Locale.ROOT).orEmpty()
        var type = when (rawType) {
            "", "none", "once" -> "None"
            "daily", "everyday" -> "Daily"
            "weekly" -> "Weekly"
            "weekday", "weekdays", "workday" -> "WeekDay"
            "monthly" -> "Monthly"
            "custom" -> "Custom"
            else -> error("unsupported repeat_type")
        }
        val hasUnit = args.has("repeat_unit") && !args.isNull("repeat_unit")
        val hasInterval = args.has("repeat_interval") && !args.isNull("repeat_interval")
        val hasDays = args.has("repeat_days_of_week") && !args.isNull("repeat_days_of_week")
        val hasEnd = args.has("repeat_end_time") && !args.isNull("repeat_end_time")
        val hasTimes = args.has("repeat_times") && !args.isNull("repeat_times")
        val reqInterval = if (hasInterval) parseExactLong(args.opt("repeat_interval"))?.toInt() ?: error("invalid repeat_interval") else 0
        var unit = ""
        if (type != "Custom" && (hasUnit || hasDays || hasTimes || reqInterval > 1)) {
            if (!hasUnit) {
                unit = when (type) {
                    "Daily" -> "Day"
                    "Monthly" -> "Month"
                    else -> "Week"
                }
            }
            type = "Custom"
        }
        val endSec = if (hasEnd) {
            val sec = parseFlexibleTimestamp(args.opt("repeat_end_time"), timeZoneId, startSeconds)
            if (startSeconds > 0L) require(sec >= startSeconds)
            sec
        } else 0L
        var interval = if (type == "None") 0 else 1
        var times = 0
        val days = ArrayList<Int>()
        if (type == "Custom") {
            if (unit.isEmpty()) {
                val rawUnit = if (hasUnit) (args.opt("repeat_unit") as? String)?.trim()?.lowercase(Locale.ROOT).orEmpty() else ""
                unit = when (rawUnit) {
                    "" -> if (hasDays) "Week" else "Day"
                    "day", "days", "daily" -> "Day"
                    "week", "weeks", "weekly" -> "Week"
                    "month", "months", "monthly" -> "Month"
                    else -> error("invalid repeat_unit")
                }
            }
            interval = if (hasInterval) reqInterval else 1
            require(interval in 1..365)
            if (hasTimes) {
                times = parseExactLong(args.opt("repeat_times"))?.toInt() ?: error("invalid repeat_times")
                require(times in 1..1000)
            }
            if (hasDays) {
                val arr = args.opt("repeat_days_of_week") as? JSONArray ?: error("invalid repeat_days_of_week")
                for (i in 0 until arr.length()) {
                    var d = parseExactLong(arr.opt(i))?.toInt() ?: error("invalid day of week")
                    if (d == 7) d = 0
                    require(d in 0..6)
                    if (d !in days) days.add(d)
                }
                days.sort()
            }
        }
        val summary = when (type) {
            "None" -> AppStrings.get(S.media_assistant_repeat_none)
            "Daily" -> AppStrings.get(S.media_assistant_repeat_daily)
            "Weekly" -> AppStrings.get(S.media_assistant_repeat_weekly)
            "WeekDay" -> AppStrings.get(S.media_assistant_repeat_weekday)
            "Monthly" -> AppStrings.get(S.media_assistant_repeat_monthly)
            else -> when (unit) {
                "Week" -> AppStrings.get(S.media_assistant_repeat_custom_weeks, interval)
                "Month" -> AppStrings.get(S.media_assistant_repeat_custom_months, interval)
                else -> AppStrings.get(S.media_assistant_repeat_custom_days, interval)
            }
        }
        return RepeatRuleSpec(type, unit, interval, endSec, times, days, summary)
    }

    private fun resolveTimeZoneId(raw: String): String {
        val trimmed = raw.trim()
        if (trimmed.isNotEmpty() && trimmed in availableTimeZones) return trimmed
        val sys = TimeZone.getDefault().id
        return if (sys.isNotBlank() && sys in availableTimeZones) sys else "Asia/Shanghai"
    }

    internal fun parseFlexibleTimestamp(value: Any?, timeZoneId: String, referenceSec: Long): Long {
        val numeric = parseExactLong(value)
        if (numeric != null) {
            require(numeric > 0L)
            return if (numeric > 32_503_680_000L) numeric / 1000L else numeric
        }
        val raw = (value as? String)?.trim().orEmpty()
        require(raw.isNotEmpty())
        raw.toLongOrNull()?.let { direct ->
            require(direct > 0L)
            return if (direct > 32_503_680_000L) direct / 1000L else direct
        }
        val tz = TimeZone.getTimeZone(resolveTimeZoneId(timeZoneId))
        if (raw.length == 10 && (raw[4] == '-' || raw[4] == '/')) {
            val fmt = SimpleDateFormat(if (raw[4] == '-') "yyyy-MM-dd" else "yyyy/MM/dd", Locale.US).apply {
                isLenient = false
                timeZone = tz
            }
            val parsedDate = runCatching { fmt.parse(raw) }.getOrNull()
            if (parsedDate != null) {
                val cal = Calendar.getInstance(tz).apply { time = parsedDate }
                if (referenceSec > 0L) {
                    val refCal = Calendar.getInstance(tz).apply { timeInMillis = referenceSec * 1000L }
                    cal.set(Calendar.HOUR_OF_DAY, refCal.get(Calendar.HOUR_OF_DAY))
                    cal.set(Calendar.MINUTE, refCal.get(Calendar.MINUTE))
                    cal.set(Calendar.SECOND, refCal.get(Calendar.SECOND))
                } else {
                    cal.set(Calendar.HOUR_OF_DAY, 9)
                    cal.set(Calendar.MINUTE, 0)
                    cal.set(Calendar.SECOND, 0)
                }
                cal.set(Calendar.MILLISECOND, 0)
                val sec = cal.timeInMillis / 1000L
                require(sec > 0L)
                return sec
            }
        }
        val tPos = maxOf(raw.indexOf('T'), raw.indexOf(' '))
        val hasOffset = raw.endsWith("Z", true) ||
            (tPos > 0 && (raw.indexOf('+', tPos) > tPos || raw.indexOf('-', tPos) > tPos))
        if (hasOffset) {
            val normalized = normalizeIsoOffset(raw)
            for (pattern in listOf("yyyy-MM-dd'T'HH:mm:ssZ", "yyyy-MM-dd'T'HH:mmZ", "yyyy-MM-dd'T'HH:mm:ss.SSSZ")) {
                val fmt = SimpleDateFormat(pattern, Locale.US).apply { isLenient = false }
                val dt = runCatching { fmt.parse(normalized) }.getOrNull()
                if (dt != null && dt.time > 0L) return dt.time / 1000L
            }
        }
        for (pattern in localDateFormats) {
            val fmt = SimpleDateFormat(pattern, Locale.US).apply {
                isLenient = false
                timeZone = tz
            }
            val dt = runCatching { fmt.parse(raw) }.getOrNull()
            if (dt != null && dt.time > 0L) return dt.time / 1000L
        }
        error("unparseable timestamp")
    }

    private fun normalizeIsoOffset(raw: String): String {
        val withT = raw.replace(' ', 'T')
        if (withT.endsWith("Z", true)) return withT.dropLast(1) + "+0000"
        val signIdx = maxOf(withT.lastIndexOf('+'), withT.lastIndexOf('-'))
        val tIdx = withT.indexOf('T')
        if (signIdx > tIdx && withT.length - signIdx == 6 && withT[signIdx + 3] == ':') {
            return withT.substring(0, signIdx + 3) + withT.substring(signIdx + 4)
        }
        return withT
    }

    private fun formatLocalTimestamp(epochSeconds: Long, timeZoneId: String): String {
        val fmt = SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).apply {
            timeZone = TimeZone.getTimeZone(resolveTimeZoneId(timeZoneId))
        }
        return fmt.format(Date(epochSeconds * 1000L))
    }

    private fun findGroup(groups: List<ContactGroupUi>, groupId: String, groupName: String): ContactGroupUi {
        val cleanId = groupId.trim()
        val cleanName = groupName.trim()
        if (cleanId.isNotEmpty()) {
            return groups.firstOrNull { it.groupId == cleanId } ?: error("group not found")
        }
        if (cleanName.isNotEmpty()) {
            val matches = groups.filter { it.name.trim().equals(cleanName, ignoreCase = true) }
            require(matches.size == 1)
            return matches.first()
        }
        error("group identifier required")
    }

    private fun findOrgMemberName(context: MeetingAssistantReadContext, userId: String): String? {
        for (members in context.deptMembers.values) {
            val m = members.firstOrNull { it.userId == userId }
            if (m != null && m.name.isNotBlank()) return m.name
        }
        return null
    }

    private fun parseExactLong(value: Any?): Long? = when (value) {
        is Int -> value.toLong()
        is Long -> value
        is Double -> if (value.isFinite() && value % 1.0 == 0.0 && value >= Long.MIN_VALUE && value <= Long.MAX_VALUE) value.toLong() else null
        else -> null
    }

    internal fun formatAppUpdateStatus(
        snapshot: AssistantAppUpdateSnapshot,
        includeOk: Boolean = false,
    ): JSONObject {
        val stateWire = when (snapshot.stage) {
            AppUpdateStage.Idle -> "idle"
            AppUpdateStage.Checking -> "checking"
            AppUpdateStage.UpToDate -> "up_to_date"
            AppUpdateStage.Available -> "available"
            AppUpdateStage.Downloading -> "downloading"
            AppUpdateStage.Ready -> "ready"
            AppUpdateStage.Verifying -> "verifying"
            AppUpdateStage.InstallerOpened -> "installer_started"
            AppUpdateStage.Failed -> "failed"
        }
        val errorWire = when {
            !snapshot.supported -> "not_configured"
            snapshot.stage == AppUpdateStage.Failed -> "failed"
            else -> "none"
        }
        return JSONObject()
            .put("appName", safe(snapshot.appName.ifBlank { "Cohavora" }))
            .put("currentVersion", safe(snapshot.currentVersion.ifBlank { "unknown" }))
            .put("supported", snapshot.supported)
            .put("checksConfigured", snapshot.supported)
            .put("channel", if (snapshot.supported) "directRelease" else "unsupported")
            .put("state", stateWire)
            .put("error", errorWire)
            .apply {
                if (includeOk) put("ok", snapshot.supported && !snapshot.timedOut && snapshot.stage != AppUpdateStage.Failed)
                if (snapshot.timedOut) put("timedOut", true)
                snapshot.progress?.let { put("downloadProgress", it.coerceIn(0, 100)) }
                snapshot.availableVersion?.takeIf { it.isNotBlank() }?.let { put("availableVersion", safe(it)) }
                if (snapshot.releaseNotes.isNotBlank()) put("releaseNotes", safe(snapshot.releaseNotes))
                if (!snapshot.availableVersion.isNullOrBlank()) put("forceUpdate", snapshot.forceUpdate)
                val msg = snapshot.message?.takeIf { it.isNotBlank() }
                    ?: if (!snapshot.supported) AppStrings.get(S.media_assistant_err_update_unsupported) else null
                if (msg != null) put("message", safe(msg))
            }
    }

    private fun meeting(item: MeetingScheduleItem) = JSONObject().put("meetingId", safe(item.id))
        .put("title", safe(item.title)).put("status", item.status.name).put("timeRange", safe(item.timeRange))
        .put("e2eeEnabled", item.e2eeEnabled).put("passwordProtected", item.password.isNotEmpty())
        .put("repeatType", safe(item.repeatType))

    private fun safe(value: String) = SafeLogRedactor.redactText(value).take(256)
}
