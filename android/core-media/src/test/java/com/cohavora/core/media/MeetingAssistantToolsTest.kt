// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AssistantAppUpdateSnapshot
import com.cohavora.core.model.AssistantMediaDeviceInfo
import com.cohavora.core.model.AssistantMediaDevicesSnapshot
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.MeetingAssistantReadContext
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.ParticipantUi
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.ScheduleStatus
import com.cohavora.core.model.UserProfileDetail
import okhttp3.Call
import okhttp3.Callback
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.Protocol
import okhttp3.Request
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import okio.Timeout
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class MeetingAssistantToolsTest {
    private fun call(name: String, arguments: String = "{}") = JSONArray().put(JSONObject()
        .put("id", "call_1").put("type", "function").put("function",
            JSONObject().put("name", name).put("arguments", arguments)))

    private fun sampleState(): MeetingRoomUiState = MeetingRoomUiState(
        meetingId = "900100",
        meetingTitle = "同步评审",
        participants = listOf(
            ParticipantUi("u_me", "林晨", "林", "主持人", "研发", false, true, false, false, 0xFF2563EB, "Android", isLocal = true),
            ParticipantUi("u_peer", "周明", "周", "参会者", "产品", false, true, false, false, 0xFF10B981, "Windows", isLocal = false),
            ParticipantUi("lk-agent-1", "AI 字幕", "AI", "Agent", "", true, false, false, false, 0xFF6B7280, "Agent", isLocal = false),
        ),
    )

    private fun sampleContext(allowAccount: Boolean = true): MeetingAssistantReadContext = MeetingAssistantReadContext(
        preferences = AppSettingsState(),
        meetings = listOf(
            MeetingScheduleItem("m1", "周五复盘", "100200", "15:00-16:00", "林晨", 2, ScheduleStatus.Scheduled, false, password = "secret"),
        ),
        contacts = listOf(
            ContactUi("u_peer", "周明", "周", "产品部", "PM", PresenceStatus.Online, "在线", "g1", true, "u_peer", "zhou@example.com", 0xFF10B981, listOf("g1"), account = "10001"),
            ContactUi("u_blk", "拉黑用户", "拉", "外部", "成员", PresenceStatus.Offline, "离线", "", false, "u_blk", "blk@example.com", 0xFF6B7280, emptyList(), isBlocked = true),
        ),
        groups = listOf(
            ContactGroupUi("g1", "核心组", 1),
            ContactGroupUi("g2", "协作组", 2),
        ),
        accountDirectoryAllowed = allowAccount,
        accountUserId = "u_me",
        accountDisplayName = "林晨",
        contactRequests = listOf(
            ContactRequestUi("req_1", "陈雪", "陈", "测试部", "你好", 0xFF10B981, accepted = false, fromUserId = "u_new"),
        ),
        orgDepartments = listOf(
            OrgDepartmentUi("d1", "研发部", "研发部", listOf("u_peer")),
            OrgDepartmentUi("d2", "保密部", "保密部", listOf("u_hidden")),
        ),
        deptMembers = mapOf(
            "d1" to listOf(ContactUi("u_peer", "周明", "周", "研发部", "工程师", PresenceStatus.Online, "在线", "", false, "u_peer", "zhou@example.com", 0xFF10B981)),
            "d2" to listOf(ContactUi("u_hidden", "隐藏成员", "隐", "保密部", "成员", PresenceStatus.Online, "在线", "", false, "u_hidden", "hidden@example.com", 0xFF10B981)),
        ),
        restrictedDeptIds = setOf("d2"),
        userProfile = UserProfileDetail("u_me", "10000", "林晨", "专注音视频", "lin@example.com", "13800000000", "架构师", listOf("研发部")),
    )

    @Test
    fun askModeAndHostScopeGateModelToolCalls() {
        assertTrue(runCatching {
            MeetingAssistantTools.invocation(call("set_camera_enabled", """{"enabled":true}"""), false, false, false)
        }.isFailure)
        assertTrue(runCatching {
            MeetingAssistantTools.invocation(call("search_contacts"), false, false, false)
        }.isFailure)
        assertTrue(runCatching {
            MeetingAssistantTools.invocation(call("schedule_meeting", """{"title":"A","start_time":"2026-12-10T10:00:00"}"""), true, true, false)
        }.isFailure)
        val end = MeetingAssistantTools.invocation(call("leave_meeting", """{"end_for_all":true}"""), true, true, false)
        assertTrue(runCatching { MeetingAssistantTools.action(end, host = false) }.isFailure)
        val malformed = MeetingAssistantTools.invocation(call("set_camera_enabled", """{"enabled":"true"}"""), true, true, false)
        assertTrue(runCatching { MeetingAssistantTools.action(malformed, host = true) }.isFailure)
    }

    @Test
    fun chatToolDoesNotReturnPrivateMessages() {
        val state = MeetingRoomUiState(chatMessages = listOf(
            ChatMessageUi("open", "A", "09:00", "公开消息", false),
            ChatMessageUi("private", "B", "09:01", "PRIVATE_CONTENT", false, isPrivate = true),
        ))
        val invocation = MeetingAssistantTools.invocation(call("get_recent_chat"), false, false, false)
        val context = MeetingAssistantReadContext(AppSettingsState(), emptyList(), emptyList(), emptyList(), false)
        val read = MeetingAssistantTools.read(invocation, state, false, context)
        assertEquals(1, read.getJSONArray("messages").length())
        assertFalse(read.toString().contains("PRIVATE_CONTENT"))
    }

    @Test
    fun hostModerationCoversAllSixWindowsActionsAndRejectsInvalidTargets() {
        val state = sampleState()
        val ctx = sampleContext()
        val validCases = listOf(
            """{"action":"mute_all","muted":true,"allow_self_unmute":true}""",
            """{"action":"set_participant_mic","target_user_id":"u_peer","enabled":false}""",
            """{"action":"set_participant_camera","target_user_id":"u_peer","enabled":false}""",
            """{"action":"transfer_host","target_user_id":"u_peer"}""",
            """{"action":"kick_participant","target_user_id":"u_peer","reason":"超时离场"}""",
            """{"action":"whiteboard_access","whiteboard_locked":true,"whiteboard_writers_open":false}""",
        )
        for (rawArgs in validCases) {
            val inv = MeetingAssistantTools.invocation(call("moderate_participants", rawArgs), true, true, true)
            val act = MeetingAssistantTools.action(inv, state, host = true, context = ctx)
            assertTrue(act.preview.isNotBlank())
        }
        // Reject self, agent, unknown target, non-host, and empty whiteboard_access
        val badCases = listOf(
            """{"action":"kick_participant","target_user_id":"u_me"}""",
            """{"action":"transfer_host","target_user_id":"lk-agent-1"}""",
            """{"action":"set_participant_mic","target_user_id":"u_missing","enabled":false}""",
            """{"action":"whiteboard_access"}""",
        )
        for (rawArgs in badCases) {
            val inv = MeetingAssistantTools.invocation(call("moderate_participants", rawArgs), true, true, true)
            assertTrue(runCatching { MeetingAssistantTools.action(inv, state, host = true, context = ctx) }.isFailure)
        }
        val kickInv = MeetingAssistantTools.invocation(
            call("moderate_participants", """{"action":"kick_participant","target_user_id":"u_peer"}"""), true, true, true
        )
        assertTrue(runCatching { MeetingAssistantTools.action(kickInv, state, host = false, context = ctx) }.isFailure)
    }

    @Test
    fun accountWriteToolsValidateSchemasAndProtectSecrets() {
        val state = sampleState()
        val ctx = sampleContext()

        val schedInv = MeetingAssistantTools.invocation(
            call("schedule_meeting", """{"title":"架构同步","start_time":"2026-12-10T15:00:00","duration_minutes":45,"password":"TopSecret123","repeat_type":"Weekly","repeat_interval":2,"repeat_days_of_week":[1,3,5],"invitee_user_ids":["u_peer"]}"""),
            true, true, true,
        )
        val schedAct = MeetingAssistantTools.action(schedInv, state, true, ctx)
        assertFalse(schedAct.preview.contains("TopSecret123"))
        assertEquals("Custom", schedAct.args.getString("repeat_type"))
        assertEquals(2, schedAct.args.getInt("repeat_interval"))
        assertEquals(45, schedAct.args.getInt("duration_minutes"))

        val updInv = MeetingAssistantTools.invocation(
            call("update_scheduled_meeting", """{"meeting_id":"m1","title":"周五复盘改期"}"""), true, false, true
        )
        assertEquals("m1", MeetingAssistantTools.action(updInv, state, false, ctx).args.getString("meeting_id"))
        // Empty update rejected
        val emptyUpd = MeetingAssistantTools.invocation(
            call("update_scheduled_meeting", """{"meeting_id":"m1"}"""), true, false, true
        )
        assertTrue(runCatching { MeetingAssistantTools.action(emptyUpd, state, false, ctx) }.isFailure)

        val grpInv = MeetingAssistantTools.invocation(
            call("manage_contact_group", """{"action":"reorder","current_name":"核心组","sort_order":3}"""), true, false, true
        )
        val grpAct = MeetingAssistantTools.action(grpInv, state, false, ctx)
        assertEquals("g1", grpAct.args.getString("group_id"))
        assertEquals(3, grpAct.args.getInt("sort_order"))

        val relInv = MeetingAssistantTools.invocation(
            call("update_contact_relation", """{"target_user_id":"u_peer","add_group_names":["协作组"],"remark":"产品负责"}"""), true, false, true
        )
        val relAct = MeetingAssistantTools.action(relInv, state, false, ctx)
        assertEquals(2, relAct.args.getJSONArray("group_ids").length())
        // Conflicting replace + delta groups rejected
        val badRel = MeetingAssistantTools.invocation(
            call("update_contact_relation", """{"target_user_id":"u_peer","group_ids":["g1"],"add_group_ids":["g2"]}"""), true, false, true
        )
        assertTrue(runCatching { MeetingAssistantTools.action(badRel, state, false, ctx) }.isFailure)

        val reqAccept = MeetingAssistantTools.invocation(
            call("manage_contact_request", """{"action":"accept","from_user_id":"u_new"}"""), true, false, true
        )
        assertEquals("req_1", MeetingAssistantTools.action(reqAccept, state, false, ctx).args.getString("request_id"))

        val profBad = MeetingAssistantTools.invocation(
            call("update_my_profile", """{"nickname":"林晨","employee_no":"E999"}"""), true, false, true
        )
        assertTrue(runCatching { MeetingAssistantTools.action(profBad, state, false, ctx) }.isFailure)

        val profOk = MeetingAssistantTools.invocation(
            call("update_my_profile", """{"nickname":"林晨·架构","signature":"音视频内核"}"""), true, false, true
        )
        assertEquals("林晨·架构", MeetingAssistantTools.action(profOk, state, false, ctx).args.getString("nickname"))

        val callBlocked = MeetingAssistantTools.invocation(
            call("call_contact", """{"target_user_id":"u_blk","media_type":"audio"}"""), true, false, true
        )
        assertTrue(runCatching { MeetingAssistantTools.action(callBlocked, state, false, ctx) }.isFailure)

        val prefOk = MeetingAssistantTools.invocation(
            call("update_client_preferences", """{"enable_microphone_on_join":false,"theme":"teal","camera_video_codec":"h265"}"""), true, false, false
        )
        val prefAct = MeetingAssistantTools.action(prefOk, state, false, ctx)
        assertEquals("teal", prefAct.args.getString("appearance_mode"))
        assertEquals("HevcPowerSave", prefAct.args.getString("codec_preference"))

        // Read-only account companions enforce restricted departments and profile edit rules
        val orgInv = MeetingAssistantTools.invocation(call("list_org_departments", """{"dept_id":"d2"}"""), false, false, true)
        val orgRead = MeetingAssistantTools.read(orgInv, state, false, ctx)
        assertTrue(orgRead.getBoolean("membersRestricted"))
        assertEquals(0, orgRead.getJSONArray("members").length())

        val reqList = MeetingAssistantTools.read(
            MeetingAssistantTools.invocation(call("list_contact_requests"), false, false, true), state, false, ctx
        )
        assertEquals(1, reqList.getInt("totalCount"))

        val myProf = MeetingAssistantTools.read(
            MeetingAssistantTools.invocation(call("get_my_profile"), false, false, true), state, false, ctx
        )
        assertFalse(myProf.getJSONObject("editRules").getBoolean("employeeNoEditable"))
    }

    private fun sampleContextWithDevicesAndUpdate(
        updateSupported: Boolean = true,
        updateStage: AppUpdateStage = AppUpdateStage.Available,
        progress: Int? = null,
        allowAccount: Boolean = true,
    ): MeetingAssistantReadContext = sampleContext(allowAccount).copy(
        preferences = AppSettingsState(
            autoMicOnJoin = false,
            autoCamOnJoin = true,
            camMirror = true,
            preferFrontCamera = true,
            audioRoute = AudioRoute.BluetoothSco,
        ),
        mediaDevices = AssistantMediaDevicesSnapshot(
            cameras = listOf(
                AssistantMediaDeviceInfo("0", "后置摄像头 (0)", isDefault = false, kind = "back"),
                AssistantMediaDeviceInfo("1", "前置摄像头 (1)", isDefault = true, kind = "front"),
            ),
            microphones = listOf(
                AssistantMediaDeviceInfo("10", "内置麦克风", isDefault = false, kind = "builtin_mic"),
                AssistantMediaDeviceInfo("11", "蓝牙通话耳机", isDefault = true, kind = "bluetooth_sco"),
            ),
            speakers = listOf(
                AssistantMediaDeviceInfo("20", "扬声器", isDefault = false, kind = "speaker"),
                AssistantMediaDeviceInfo("21", "蓝牙通话耳机", isDefault = true, kind = "bluetooth_sco"),
            ),
            selectedCameraDeviceId = "1",
            selectedMicrophoneDeviceId = "11",
            selectedSpeakerDeviceId = "21",
            activeAudioRoute = "蓝牙耳机优先",
        ),
        appUpdate = AssistantAppUpdateSnapshot(
            appName = "Cohavora",
            currentVersion = "3.6.0",
            supported = updateSupported,
            stage = updateStage,
            availableVersion = if (updateSupported && updateStage != AppUpdateStage.UpToDate && updateStage != AppUpdateStage.Idle) "3.6.1" else null,
            releaseNotes = if (updateSupported) "修复若干稳定性问题" else "",
            forceUpdate = false,
            progress = progress,
            message = if (updateStage == AppUpdateStage.Failed) "无法取得有效的签名更新清单。" else null,
        ),
    )

    private fun catalogNames(
        writes: Boolean,
        host: Boolean,
        account: Boolean,
        inMeeting: Boolean,
    ): Set<String> {
        val arr = MeetingAssistantTools.catalog(writes, host, account, inMeeting)
        return (0 until arr.length()).map { arr.getJSONObject(it).getJSONObject("function").getString("name") }.toSet()
    }

    private class FakeCall(private val responseBodyJson: String) : Call {
        private var executed = false
        private var canceled = false
        private val req = Request.Builder().url("https://example.com/v1/chat/completions").build()

        override fun request(): Request = req
        override fun execute(): Response = buildResponse()
        override fun enqueue(responseCallback: Callback) {
            executed = true
            if (canceled) return
            responseCallback.onResponse(this, buildResponse())
        }
        override fun cancel() { canceled = true }
        override fun isExecuted(): Boolean = executed
        override fun isCanceled(): Boolean = canceled
        override fun timeout(): Timeout = Timeout.NONE
        override fun clone(): Call = FakeCall(responseBodyJson)

        private fun buildResponse(): Response = Response.Builder()
            .request(req)
            .protocol(Protocol.HTTP_1_1)
            .code(200)
            .message("OK")
            .body(responseBodyJson.toResponseBody("application/json".toMediaType()))
            .build()
    }

    @Test
    fun sixNewDesktopToolsRegisterSchemasValidateAndPreview() {
        val idleState = MeetingRoomUiState()
        val ctx = sampleContextWithDevicesAndUpdate(
            updateSupported = true,
            updateStage = AppUpdateStage.Downloading,
            progress = 42,
        )

        // 1. list_media_devices (ReadOnly, rejects extra arguments)
        val devInv = MeetingAssistantTools.invocation(call("list_media_devices"), false, false, false, inMeeting = false)
        val devRead = MeetingAssistantTools.read(devInv, idleState, false, ctx, inMeeting = false)
        assertEquals(2, devRead.getJSONArray("cameras").length())
        assertEquals("1", devRead.getString("selectedCameraDeviceId"))
        assertEquals("11", devRead.getString("selectedMicrophoneDeviceId"))
        assertEquals("21", devRead.getString("selectedSpeakerDeviceId"))
        assertEquals("BluetoothSco", devRead.getString("audioRoute"))
        assertTrue(devRead.getBoolean("preferFrontCamera"))
        val badDevInv = MeetingAssistantTools.invocation(call("list_media_devices", """{"extra":true}"""), false, false, false, inMeeting = false)
        assertTrue(runCatching { MeetingAssistantTools.read(badDevInv, idleState, false, ctx, inMeeting = false) }.isFailure)

        // 2. set_join_media_preferences (RequiresConfirmation)
        val joinPrefInv = MeetingAssistantTools.invocation(
            call("set_join_media_preferences", """{"enable_microphone_on_join":true,"enable_camera_on_join":false,"mirror_mode":"off","prefer_front_camera":false}"""),
            writes = true, host = false, account = false, inMeeting = false,
        )
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val joinPrefAct = MeetingAssistantTools.action(joinPrefInv, idleState, false, ctx, inMeeting = false)
            assertTrue(joinPrefAct.args.getBoolean("enable_microphone_on_join"))
            assertFalse(joinPrefAct.args.getBoolean("enable_camera_on_join"))
            assertFalse(joinPrefAct.args.getBoolean("cam_mirror"))
            assertFalse(joinPrefAct.args.getBoolean("prefer_front_camera"))
            assertTrue(joinPrefAct.preview.contains("入会默认麦克风"))
            assertTrue(joinPrefAct.preview.contains("摄像头镜像"))
        }
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val joinPrefAct = MeetingAssistantTools.action(joinPrefInv, idleState, false, ctx, inMeeting = false)
            assertTrue(joinPrefAct.preview.contains("Default join microphone"))
            assertTrue(joinPrefAct.preview.contains("Camera mirror"))
        }

        // Reject empty args and conflicting cam_mirror + mirror_mode
        val emptyJoinPref = MeetingAssistantTools.invocation(call("set_join_media_preferences", "{}"), true, false, false, inMeeting = false)
        assertTrue(runCatching { MeetingAssistantTools.action(emptyJoinPref, idleState, false, ctx, inMeeting = false) }.isFailure)
        val conflictJoinPref = MeetingAssistantTools.invocation(
            call("set_join_media_preferences", """{"cam_mirror":true,"mirror_mode":"off"}"""),
            true, false, false, inMeeting = false,
        )
        assertTrue(runCatching { MeetingAssistantTools.action(conflictJoinPref, idleState, false, ctx, inMeeting = false) }.isFailure)

        // 3. get_app_update_status (ReadOnly)
        val updStatusInv = MeetingAssistantTools.invocation(call("get_app_update_status"), false, false, false, inMeeting = false)
        val updStatus = MeetingAssistantTools.read(updStatusInv, idleState, false, ctx, inMeeting = false)
        assertEquals("3.6.0", updStatus.getString("currentVersion"))
        assertTrue(updStatus.getBoolean("supported"))
        assertTrue(updStatus.getBoolean("checksConfigured"))
        assertEquals("downloading", updStatus.getString("state"))
        assertEquals(42, updStatus.getInt("downloadProgress"))
        assertEquals("3.6.1", updStatus.getString("availableVersion"))

        // 4. check_for_updates (ReadOnly — available even when writes = false)
        assertTrue("check_for_updates" in catalogNames(writes = false, host = false, account = false, inMeeting = false))
        val checkInv = MeetingAssistantTools.invocation(call("check_for_updates"), false, false, false, inMeeting = false)
        val checkRead = MeetingAssistantTools.read(checkInv, idleState, false, ctx, inMeeting = false)
        assertTrue(checkRead.getBoolean("ok"))
        assertTrue(checkRead.getBoolean("supported"))

        // 5. control_app_update (RequiresConfirmation)
        val dlInv = MeetingAssistantTools.invocation(call("control_app_update", """{"action":"download"}"""), true, false, false, inMeeting = false)
        val dlAct = MeetingAssistantTools.action(dlInv, idleState, false, ctx, inMeeting = false)
        assertEquals("download", dlAct.args.getString("action"))
        assertTrue(dlAct.preview.contains("3.6.1"))
        val badCtrlInv = MeetingAssistantTools.invocation(call("control_app_update", """{"action":"force_reboot"}"""), true, false, false, inMeeting = false)
        assertTrue(runCatching { MeetingAssistantTools.action(badCtrlInv, idleState, false, ctx, inMeeting = false) }.isFailure)

        // 6. join_or_start_meeting (RequiresConfirmation, lobby only)
        val joinInv = MeetingAssistantTools.invocation(
            call("join_or_start_meeting", """{"mode":"join","meeting_id":"842 910-365","password":"JoinSecret99","title":"评审会","enable_microphone_on_join":false,"enable_camera_on_join":true}"""),
            writes = true, host = false, account = false, inMeeting = false,
        )
        val joinAct = MeetingAssistantTools.action(joinInv, idleState, false, ctx, inMeeting = false)
        assertEquals("join", joinAct.args.getString("mode"))
        assertEquals("842910365", joinAct.args.getString("meeting_id"))
        assertEquals("JoinSecret99", joinAct.args.getString("password"))
        assertFalse(joinAct.preview.contains("JoinSecret99"))
        assertTrue(joinAct.preview.contains("842910365"))

        val quickInv = MeetingAssistantTools.invocation(
            call("join_or_start_meeting", """{"mode":"quick_meeting","title":"架构快闪","duration_minutes":45}"""),
            writes = true, host = false, account = false, inMeeting = false,
        )
        val quickAct = MeetingAssistantTools.action(quickInv, idleState, false, ctx, inMeeting = false)
        assertEquals("quick_meeting", quickAct.args.getString("mode"))
        assertEquals("架构快闪", quickAct.args.getString("title"))
        assertEquals(45, quickAct.args.getInt("duration_minutes"))

        // Reject invalid duration or mismatched fields
        val badDuration = MeetingAssistantTools.invocation(
            call("join_or_start_meeting", """{"mode":"quick_meeting","duration_minutes":5}"""),
            true, false, false, inMeeting = false,
        )
        assertTrue(runCatching { MeetingAssistantTools.action(badDuration, idleState, false, ctx, inMeeting = false) }.isFailure)
        val badQuickWithId = MeetingAssistantTools.invocation(
            call("join_or_start_meeting", """{"mode":"quick_meeting","meeting_id":"842910365"}"""),
            true, false, false, inMeeting = false,
        )
        assertTrue(runCatching { MeetingAssistantTools.action(badQuickWithId, idleState, false, ctx, inMeeting = false) }.isFailure)
    }

    @Test
    fun lobbyAndInMeetingToolVisibilityAndPrivilegeRejection() {
        val inMeetingOnlyTools = setOf(
            "get_meeting_overview",
            "list_participants",
            "get_recent_chat",
            "get_recent_transcripts",
            "get_telemetry_snapshot",
            "set_microphone_muted",
            "set_camera_enabled",
            "send_meeting_chat",
            "control_collaboration_state",
            "leave_meeting",
            "moderate_participants",
            "call_contact",
        )
        val globalReadTools = setOf(
            "get_client_preferences",
            "get_join_media_preferences",
            "list_media_devices",
            "get_app_update_status",
            "check_for_updates",
        )
        val globalWriteTools = setOf(
            "update_client_preferences",
            "set_join_media_preferences",
            "control_app_update",
        )

        val lobbyReadOnly = catalogNames(writes = false, host = true, account = false, inMeeting = false)
        assertEquals(globalReadTools, lobbyReadOnly)

        val lobbyNoAccount = catalogNames(writes = true, host = true, account = false, inMeeting = false)
        assertEquals(globalReadTools + globalWriteTools + "join_or_start_meeting", lobbyNoAccount)

        val lobbyFull = catalogNames(writes = true, host = true, account = true, inMeeting = false)
        for (toolName in inMeetingOnlyTools) {
            assertFalse("Lobby must not expose $toolName", toolName in lobbyFull)
            assertTrue(
                "Lobby must reject invocation of $toolName",
                runCatching {
                    MeetingAssistantTools.invocation(call(toolName), writes = true, host = true, account = true, inMeeting = false)
                }.isFailure,
            )
        }
        assertTrue("join_or_start_meeting" in lobbyFull)
        assertTrue("list_scheduled_meetings" in lobbyFull)
        assertTrue("search_contacts" in lobbyFull)

        val inMeetingFull = catalogNames(writes = true, host = true, account = true, inMeeting = true)
        assertFalse("In-meeting must not expose join_or_start_meeting", "join_or_start_meeting" in inMeetingFull)
        assertTrue(
            runCatching {
                MeetingAssistantTools.invocation(
                    call("join_or_start_meeting", """{"mode":"quick_meeting"}"""),
                    writes = true, host = true, account = true, inMeeting = true,
                )
            }.isFailure,
        )
        for (toolName in inMeetingOnlyTools + globalReadTools + globalWriteTools) {
            assertTrue("In-meeting should expose $toolName", toolName in inMeetingFull)
        }
    }

    @Test
    fun updaterToolsEnforceChannelAndInMeetingInstallBlocks() {
        val idleState = MeetingRoomUiState()
        val activeState = sampleState().copy(connectionState = RoomConnectionBannerState.Connected)

        // Non-directRelease build (supported = false)
        val unsupportedCtx = sampleContextWithDevicesAndUpdate(updateSupported = false, updateStage = AppUpdateStage.Idle)
        val statusRes = MeetingAssistantTools.read(
            MeetingAssistantTools.invocation(call("get_app_update_status"), false, false, false, inMeeting = false),
            idleState, false, unsupportedCtx, inMeeting = false,
        )
        assertFalse(statusRes.getBoolean("supported"))
        assertFalse(statusRes.getBoolean("checksConfigured"))
        assertEquals("not_configured", statusRes.getString("error"))

        val checkRes = MeetingAssistantTools.read(
            MeetingAssistantTools.invocation(call("check_for_updates"), false, false, false, inMeeting = false),
            idleState, false, unsupportedCtx, inMeeting = false,
        )
        assertFalse(checkRes.getBoolean("ok"))
        assertFalse(checkRes.getBoolean("supported"))
        assertEquals("not_configured", checkRes.getString("error"))

        for (act in listOf("download", "install", "cancel")) {
            val inv = MeetingAssistantTools.invocation(call("control_app_update", """{"action":"$act"}"""), true, false, false, inMeeting = false)
            assertTrue(
                "Non-directRelease must block control_app_update($act)",
                runCatching { MeetingAssistantTools.action(inv, idleState, false, unsupportedCtx, inMeeting = false) }.isFailure,
            )
        }

        // directRelease build: install blocked in meeting, allowed in idle lobby; download/cancel allowed in meeting
        val readyCtx = sampleContextWithDevicesAndUpdate(updateSupported = true, updateStage = AppUpdateStage.Ready)
        val installInMeetingInv = MeetingAssistantTools.invocation(
            call("control_app_update", """{"action":"install"}"""),
            writes = true, host = false, account = false, inMeeting = true,
        )
        assertTrue(
            runCatching { MeetingAssistantTools.action(installInMeetingInv, activeState, false, readyCtx, inMeeting = true) }.isFailure
        )
        val installWithActiveRoomState = MeetingAssistantTools.invocation(
            call("control_app_update", """{"action":"install"}"""),
            writes = true, host = false, account = false, inMeeting = false,
        )
        assertTrue(
            runCatching { MeetingAssistantTools.action(installWithActiveRoomState, activeState, false, readyCtx, inMeeting = false) }.isFailure
        )

        val installInLobbyAct = MeetingAssistantTools.action(installWithActiveRoomState, idleState, false, readyCtx, inMeeting = false)
        assertEquals("install", installInLobbyAct.args.getString("action"))

        val downloadInMeetingInv = MeetingAssistantTools.invocation(
            call("control_app_update", """{"action":"download"}"""),
            writes = true, host = false, account = false, inMeeting = true,
        )
        val downloadInMeetingAct = MeetingAssistantTools.action(downloadInMeetingInv, activeState, false, readyCtx, inMeeting = true)
        assertEquals("download", downloadInMeetingAct.args.getString("action"))
    }

    @Test
    fun lobbySessionInvalidatesPendingJoinOnAccountSwitchOrMeetingJoinAndCancelsAsyncUpdateCheck() {
        val idleState = MeetingRoomUiState()
        val ctx = sampleContextWithDevicesAndUpdate(updateSupported = true, updateStage = AppUpdateStage.Available)
        val joinCallResponse = JSONObject().put(
            "choices",
            JSONArray().put(
                JSONObject().put(
                    "message",
                    JSONObject().put(
                        "tool_calls",
                        call("join_or_start_meeting", """{"mode":"join","meeting_id":"900100","password":"HiddenPwd"}"""),
                    ),
                )
            ),
        ).toString()

        // A. Account switch invalidates pending lobby join action
        var lastUi = MeetingAssistantUi()
        var accountValid = true
        val sessionA = MeetingAssistantSession(
            post = { it() },
            project = { lastUi = it },
            requestFactory = { _, _, _, _ -> FakeCall(joinCallResponse) },
        )
        sessionA.start(
            endpoint = "https://example.com/v1/chat/completions",
            model = "gpt-test",
            key = "sk-test",
            prompt = "帮我加入会议 900100",
            writes = true,
            host = false,
            context = ctx,
            inMeeting = false,
        ) { if (accountValid) idleState else null }

        assertNotNull(lastUi.pending)
        assertFalse(lastUi.pending!!.contains("HiddenPwd"))
        val pendingIdA = lastUi.pendingId
        accountValid = false // Simulate account switch / logout
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertNull(sessionA.take(pendingIdA, confirmed = true, expectedInMeeting = false))
            assertTrue(lastUi.answer.orEmpty().contains("已失效"))
        }
        AppLocale.withLanguageForTest(AppLanguage.English) {
            var accountValidEn = true
            val sessionEn = MeetingAssistantSession(
                post = { it() },
                project = { lastUi = it },
                requestFactory = { _, _, _, _ -> FakeCall(joinCallResponse) },
            )
            sessionEn.start(
                endpoint = "https://example.com/v1/chat/completions",
                model = "gpt-test",
                key = "sk-test",
                prompt = "Join meeting 900100",
                writes = true,
                host = false,
                context = ctx,
                inMeeting = false,
            ) { if (accountValidEn) idleState else null }
            val pendingIdEn = lastUi.pendingId
            accountValidEn = false
            assertNull(sessionEn.take(pendingIdEn, confirmed = true, expectedInMeeting = false))
            assertTrue(lastUi.answer.orEmpty().contains("expired"))
        }

        // B. Joining a meeting (reset / mode mismatch) invalidates pending lobby action
        val sessionB = MeetingAssistantSession(
            post = { it() },
            project = { lastUi = it },
            requestFactory = { _, _, _, _ -> FakeCall(joinCallResponse) },
        )
        sessionB.start(
            endpoint = "https://example.com/v1/chat/completions",
            model = "gpt-test",
            key = "sk-test",
            prompt = "帮我加入会议 900100",
            writes = true,
            host = false,
            context = ctx,
            inMeeting = false,
        ) { idleState }
        val pendingIdB = lastUi.pendingId
        assertTrue(pendingIdB > 0L)
        // Mode mismatch (calling in-meeting take for a lobby pending action) must reject
        assertNull(sessionB.take(pendingIdB, confirmed = true, expectedInMeeting = true))

        // Reset (e.g., meeting joined or account switched) clears pending action
        sessionB.start(
            endpoint = "https://example.com/v1/chat/completions",
            model = "gpt-test",
            key = "sk-test",
            prompt = "帮我加入会议 900100",
            writes = true,
            host = false,
            context = ctx,
            inMeeting = false,
        ) { idleState }
        val pendingIdB2 = lastUi.pendingId
        sessionB.reset()
        assertNull(sessionB.take(pendingIdB2, confirmed = true, expectedInMeeting = false))

        // C. Async check_for_updates read is cancelled cleanly on reset and ignores late callback
        val checkCallResponse = JSONObject().put(
            "choices",
            JSONArray().put(
                JSONObject().put(
                    "message",
                    JSONObject().put("tool_calls", call("check_for_updates", "{}")),
                )
            ),
        ).toString()
        val finalAnswerResponse = JSONObject().put(
            "choices",
            JSONArray().put(
                JSONObject().put("message", JSONObject().put("content", "当前已是最新版本 3.6.0。"))
            ),
        ).toString()

        var requestCount = 0
        var cancelInvoked = false
        var deferredFinish: ((JSONObject) -> Unit)? = null
        val sessionC = MeetingAssistantSession(
            post = { it() },
            project = { lastUi = it },
            requestFactory = { _, _, _, _ ->
                requestCount += 1
                FakeCall(if (requestCount == 1) checkCallResponse else finalAnswerResponse)
            },
        )
        sessionC.start(
            endpoint = "https://example.com/v1/chat/completions",
            model = "gpt-test",
            key = "sk-test",
            prompt = "检查有没有新版本",
            writes = false,
            host = false,
            context = ctx,
            inMeeting = false,
            asyncRead = { _, finish ->
                deferredFinish = finish
                { cancelInvoked = true }
            },
        ) { idleState }

        assertTrue(lastUi.busy)
        assertNotNull(deferredFinish)
        sessionC.reset()
        assertTrue(cancelInvoked)
        // Late callback after reset must not trigger a follow-up LLM request
        deferredFinish?.invoke(MeetingAssistantTools.formatAppUpdateStatus(ctx.appUpdate, includeOk = true))
        assertEquals(1, requestCount)

        // D. Normal completion of async check_for_updates produces follow-up answer and increments answerSeq
        requestCount = 0
        val sessionD = MeetingAssistantSession(
            post = { it() },
            project = { lastUi = it },
            requestFactory = { _, _, _, _ ->
                requestCount += 1
                FakeCall(if (requestCount == 1) checkCallResponse else finalAnswerResponse)
            },
        )
        sessionD.start(
            endpoint = "https://example.com/v1/chat/completions",
            model = "gpt-test",
            key = "sk-test",
            prompt = "检查有没有新版本",
            writes = false,
            host = false,
            context = ctx,
            inMeeting = false,
            asyncRead = { _, finish ->
                finish(MeetingAssistantTools.formatAppUpdateStatus(ctx.appUpdate, includeOk = true))
                null
            },
        ) { idleState }

        assertEquals(2, requestCount)
        assertEquals("当前已是最新版本 3.6.0。", lastUi.answer)
        assertTrue(lastUi.answerSeq > 0L)
    }
}
