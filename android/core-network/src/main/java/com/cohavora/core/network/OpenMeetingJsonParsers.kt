// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.ActiveSessionInfo
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AuthUserSession
import com.cohavora.core.model.RefreshTokenResult
import com.cohavora.core.model.CallAcceptedPayload
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallMode
import com.cohavora.core.model.CallSessionState
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactSnapshotData
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.DeptMembersPage
import com.cohavora.core.model.E2eePolicyState
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MeetingScheduleItem
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.OrgTreeData
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ScheduleStatus
import com.cohavora.core.model.UserPresenceItem
import com.cohavora.core.model.UserProfileDetail
import java.text.SimpleDateFormat
import java.util.Date
import kotlin.math.abs
import org.json.JSONArray
import org.json.JSONObject

private val AVATAR_SWATCHES = longArrayOf(
    0xFF0D7A67,
    0xFF0969DA,
    0xFF7C3AED,
    0xFFD97706,
    0xFF0891B2,
    0xFFDC2626
)

fun avatarColorForIdentity(identity: String): Long {
    val idx = abs(identity.hashCode()) % AVATAR_SWATCHES.size
    return AVATAR_SWATCHES[idx]
}

fun JSONObject.safeString(key: String, fallback: String = ""): String {
    if (!has(key) || isNull(key)) return fallback
    return optString(key, fallback)
}

fun JSONObject.safeLong(key: String, fallback: Long = 0L): Long {
    if (!has(key) || isNull(key)) return fallback
    val raw = opt(key)
    return when (raw) {
        is Number -> raw.toLong()
        is String -> raw.trim().toLongOrNull() ?: fallback
        else -> fallback
    }
}

fun JSONObject.safeStringList(key: String): List<String> {
    val arr = optJSONArray(key) ?: return emptyList()
    val out = ArrayList<String>(arr.length())
    for (i in 0 until arr.length()) {
        if (!arr.isNull(i)) {
            val s = arr.optString(i, "").trim()
            if (s.isNotEmpty()) out.add(s)
        }
    }
    return out
}

object OpenMeetingJsonParsers {

    fun parseActiveSessionInfo(obj: JSONObject): ActiveSessionInfo = ActiveSessionInfo(
        sessionId = obj.safeString("sessionID"),
        deviceId = obj.safeString("deviceID"),
        deviceName = obj.safeString("deviceName"),
        appVersion = obj.safeString("appVersion"),
        platform = obj.safeString("platform"),
        platformGroup = obj.safeString("platformGroup"),
        createdAtMs = obj.safeLong("createdAtMs", 0L),
        lastActiveAtMs = obj.safeLong("lastActiveAtMs", 0L),
        isCurrent = obj.optBoolean("isCurrent", false),
        online = if (obj.has("online")) obj.optBoolean("online", true) else true
    )

    fun parseActiveSessionArray(arr: JSONArray?): List<ActiveSessionInfo> {
        if (arr == null || arr.length() == 0) return emptyList()
        val out = ArrayList<ActiveSessionInfo>(arr.length())
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            val item = parseActiveSessionInfo(obj)
            if (item.sessionId.isNotEmpty() || item.deviceId.isNotEmpty()) {
                out.add(item)
            }
        }
        return out
    }

    private fun JSONObject.sessionField(name: String): String? =
        (opt(name) as? String)?.takeIf { it.isNotBlank() }

    fun parseRefreshTokenResult(data: JSONObject): RefreshTokenResult? {
        val accessToken = data.sessionField("accessToken") ?: return null
        return RefreshTokenResult(
            accessToken = accessToken,
            refreshToken = data.sessionField("refreshToken") ?: return null,
            sessionId = data.sessionField("sessionID") ?: return null,
            tokenVersion = data.safeLong("tokenVersion", 0L),
            accessTokenExpiresAtMs = data.safeLong("accessTokenExpiresAtMs", 0L),
            refreshTokenExpiresAtMs = data.safeLong("refreshTokenExpiresAtMs", 0L),
            serverTimeMs = data.safeLong("serverTimeMs", 0L)
        )
    }

    fun parseLoginSession(
        data: JSONObject,
        accountInput: String,
        serverBaseUrl: String,
        registrationBaseUrl: String,
        allowInsecureHttp: Boolean
    ): AuthUserSession? {
        val token = data.sessionField("accessToken") ?: return null
        val userId = data.sessionField("userID") ?: return null
        val nowMs = System.currentTimeMillis()
        val serverTimeMs = data.safeLong("serverTimeMs", 0L)
        val clockOffsetMs = if (serverTimeMs > 0L) serverTimeMs - nowMs else 0L
        val issuedAtMs = if (serverTimeMs > 0L) serverTimeMs else nowMs
        return AuthUserSession(
            userId = userId,
            account = accountInput.ifBlank { userId },
            nickname = data.safeString("nickname"),
            faceUrl = data.safeString("faceURL"),
            token = token,
            serverBaseUrl = serverBaseUrl,
            registrationBaseUrl = registrationBaseUrl.ifBlank { serverBaseUrl },
            allowInsecureHttp = allowInsecureHttp,
            refreshToken = data.sessionField("refreshToken") ?: return null,
            sessionId = data.sessionField("sessionID") ?: return null,
            tokenVersion = data.safeLong("tokenVersion", 0L),
            accessIssuedAtMs = issuedAtMs,
            accessTokenExpiresAtMs = data.safeLong("accessTokenExpiresAtMs", 0L),
            refreshTokenExpiresAtMs = data.safeLong("refreshTokenExpiresAtMs", 0L),
            serverClockOffsetMs = clockOffsetMs,
            initialActiveSessions = parseActiveSessionArray(data.optJSONArray("activeSessions")),
            isGuest = (data.opt("isGuest") as? Boolean == true) || userId.startsWith("guest_"),
            isLocalOnlyGuest = false
        )
    }

    fun parseLiveKitCredentials(data: JSONObject, fallbackMeetingId: String = ""): LiveKitAuthCredentials {
        val lk = data.optJSONObject("liveKit") ?: JSONObject()
        val detail = data.optJSONObject("detail")
        val info = detail?.optJSONObject("info")
        val meetingId = info?.optJSONObject("systemGenerated")?.safeString("meetingID").orEmpty()
            .ifBlank { data.safeString("meetingID") }
            .ifBlank { lk.safeString("meetingID") }
            .ifBlank { fallbackMeetingId }
        val e2eeRequired =
            (lk.opt("e2eeRequired") as? Boolean)
                ?: (data.optJSONObject("session")?.opt("e2eeRequired") as? Boolean)
                ?: (data.opt("e2eeRequired") as? Boolean)
                ?: (detail?.opt("e2eeRequired") as? Boolean)
                ?: (info?.opt("e2eeRequired") as? Boolean)
        return LiveKitAuthCredentials(
            url = lk.safeString("url"),
            token = lk.safeString("token"),
            meetingId = meetingId,
            e2eeRequired = e2eeRequired
        )
    }

    fun parseExplicitE2eePolicyState(obj: JSONObject?): E2eePolicyState =
        E2eePolicyState.fromConfirmedBoolean(obj?.opt("e2eeRequired") as? Boolean)

    fun parseMeetingDetail(obj: JSONObject): MeetingScheduleItem? {
        val info = obj.optJSONObject("info") ?: return null
        val sys = info.optJSONObject("systemGenerated") ?: return null
        val creator = info.optJSONObject("creatorDefinedMeeting") ?: return null
        val meetingId = sys.safeString("meetingID")
        if (meetingId.isEmpty()) return null

        val rawStatus = sys.safeString("status")
        val status = when (rawStatus) {
            "In-Progress" -> ScheduleStatus.Live
            "Scheduled" -> ScheduleStatus.Upcoming
            "Completed" -> ScheduleStatus.Completed
            else -> ScheduleStatus.Unknown
        }

        val scheduledSec = creator.safeLong("scheduledTime", 0L)
        val durationSec = creator.safeLong("meetingDuration", 0L)
        val startSec = sys.safeLong("startTime", 0L)
        val effectiveStart = if (startSec > 0L) startSec else scheduledSec
        val timeRange = formatMeetingTimeRange(effectiveStart, durationSec)

        val invitees = obj.safeStringList("inviteeUserIDs")
        val creatorUserId = sys.safeString("creatorUserID")
        val hostUserId = creator.safeString("hostUserID").ifBlank { creatorUserId }
        val hostName = sys.safeString("creatorNickname").ifBlank { hostUserId }
        val title = creator.safeString("title").ifBlank { AppStrings.get(S.net_default_video_meeting_title, meetingId) }
        val repeatType = obj.optJSONObject("repeatInfo")?.safeString("repeatType")?.ifBlank { "None" } ?: "None"
        val settingObj = obj.optJSONObject("setting")
        val e2eeState = parseExplicitE2eePolicyState(obj)
        val password = creator.safeString("password")
        val hasPassword = password.isNotBlank() ||
            obj.optBoolean("hasPassword", false) ||
            info.optBoolean("hasPassword", false) ||
            creator.optBoolean("hasPassword", false) ||
            (settingObj?.optBoolean("hasPassword", false) ?: false)

        return MeetingScheduleItem(
            id = meetingId,
            title = title,
            meetingCode = meetingId,
            timeRange = timeRange,
            hostName = hostName.ifBlank { AppStrings.get(S.net_default_host_name) },
            participantCount = maxOf(1, invitees.size + 1),
            status = status,
            e2eeEnabled = e2eeState == E2eePolicyState.ENABLED,
            creatorUserId = creatorUserId,
            hostUserId = hostUserId,
            scheduledTimeSeconds = scheduledSec,
            durationSeconds = durationSec,
            password = password,
            timeZone = creator.safeString("timeZone").ifBlank { "Asia/Shanghai" },
            repeatType = repeatType,
            inviteeUserIds = invitees,
            canParticipantsEnableCamera = settingObj?.optBoolean("canParticipantsEnableCamera", true) ?: true,
            canParticipantsUnmuteMicrophone = settingObj?.optBoolean("canParticipantsUnmuteMicrophone", true) ?: true,
            canParticipantsShareScreen = settingObj?.optBoolean("canParticipantsShareScreen", true) ?: true,
            displayStartTimeSeconds = effectiveStart,
            e2eeState = e2eeState,
            hasPassword = hasPassword
        )
    }

    fun parseMeetingList(data: JSONObject): List<MeetingScheduleItem> {
        val arr = data.optJSONArray("meetingDetails") ?: return emptyList()
        val out = ArrayList<MeetingScheduleItem>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i) ?: continue
            parseMeetingDetail(item)?.let { out.add(it) }
        }
        return out
    }

    fun parseUserPresence(obj: JSONObject): UserPresenceItem = UserPresenceItem(
        userId = obj.safeString("userID"),
        status = PresenceStatus.fromWire(obj.safeString("status")),
        meetingId = obj.safeString("meetingID"),
        updatedAtMs = obj.safeLong("updatedAtMs", 0L)
    )

    fun parseUserProfileAsContact(
        profile: JSONObject,
        remark: String = "",
        starred: Boolean = false,
        groupIds: List<String> = emptyList(),
        presence: PresenceStatus = PresenceStatus.Offline,
        isBlocked: Boolean = false,
        isIntimate: Boolean = false
    ): ContactUi {
        val userId = profile.safeString("userID")
        val nickname = profile.safeString("nickname")
        val account = profile.safeString("account")
        val display = remark.trim().ifEmpty { nickname.trim().ifEmpty { account.trim().ifEmpty { userId } } }
        val depts = profile.safeStringList("departmentNames")
        val title = profile.safeString("jobTitle")
        val email = profile.safeString("email")
        val cleanGroups = groupIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        val primaryGroup = cleanGroups.firstOrNull().orEmpty()
        return ContactUi(
            userId = userId,
            name = display,
            shortName = display.firstOrNull()?.uppercaseChar()?.toString() ?: "?",
            // Store raw department and title so UI fallback labels track active locale changes dynamically.
            department = depts.firstOrNull().orEmpty(),
            title = title.trim(),
            status = presence,
            statusDetail = presence.label,
            groupId = primaryGroup,
            groupIds = cleanGroups,
            starred = starred,
            personalMeetingCode = account,
            email = email,
            avatarColorHex = avatarColorForIdentity(userId),
            remark = remark.trim(),
            signature = profile.safeString("signature"),
            phone = profile.safeString("phone"),
            account = account,
            employeeNo = profile.safeString("employeeNo"),
            isBlocked = isBlocked,
            isIntimate = isIntimate
        )
    }

    fun parseUserProfileDetail(data: JSONObject): UserProfileDetail {
        val prof = data.optJSONObject("profile") ?: JSONObject()
        return UserProfileDetail(
            userId = prof.safeString("userID"),
            account = prof.safeString("account"),
            nickname = prof.safeString("nickname"),
            signature = prof.safeString("signature"),
            email = prof.safeString("email"),
            phone = prof.safeString("phone"),
            jobTitle = prof.safeString("jobTitle"),
            departmentNames = prof.safeStringList("departmentNames")
        )
    }

    fun parseManageContactGroupResponse(data: JSONObject): List<ContactGroupUi> {
        val groupsArr = data.optJSONArray("groups")
        if (groupsArr != null) {
            val out = ArrayList<ContactGroupUi>(groupsArr.length())
            for (i in 0 until groupsArr.length()) {
                val g = groupsArr.optJSONObject(i) ?: continue
                val gid = g.safeString("groupID")
                if (gid.isNotEmpty()) {
                    out.add(
                        ContactGroupUi(
                            groupId = gid,
                            name = g.safeString("name").ifBlank { gid },
                            sortOrder = g.optInt("sortOrder", i)
                        )
                    )
                }
            }
            return out
        }
        val single = data.optJSONObject("group") ?: return emptyList()
        val gid = single.safeString("groupID")
        return if (gid.isNotEmpty()) {
            listOf(ContactGroupUi(gid, single.safeString("name").ifBlank { gid }, single.optInt("sortOrder", 0)))
        } else {
            emptyList()
        }
    }

    fun parseContactSnapshot(data: JSONObject): ContactSnapshotData {
        val groupsArr = data.optJSONArray("groups") ?: JSONArray()
        val groups = ArrayList<ContactGroupUi>(groupsArr.length())
        for (i in 0 until groupsArr.length()) {
            val g = groupsArr.optJSONObject(i) ?: continue
            val gid = g.safeString("groupID")
            if (gid.isNotEmpty()) {
                groups.add(
                    ContactGroupUi(
                        groupId = gid,
                        name = g.safeString("name").ifBlank { gid },
                        sortOrder = g.optInt("sortOrder", i)
                    )
                )
            }
        }

        val contactsArr = data.optJSONArray("contacts") ?: JSONArray()
        val contacts = ArrayList<ContactUi>(contactsArr.length())
        val blockedContacts = ArrayList<ContactUi>()
        for (i in 0 until contactsArr.length()) {
            val rel = contactsArr.optJSONObject(i) ?: continue
            val targetId = rel.safeString("targetUserID")
            if (targetId.isEmpty()) continue
            val blocked = rel.optBoolean("isBlocked", false)
            val intimate = rel.optBoolean("isIntimate", false)
            val prof = rel.optJSONObject("profile") ?: JSONObject().put("userID", targetId)
            val contact = parseUserProfileAsContact(
                profile = prof,
                remark = rel.safeString("remark"),
                starred = rel.optBoolean("isFavorite", false),
                groupIds = rel.safeStringList("groupIDs"),
                isBlocked = blocked,
                isIntimate = intimate
            )
            if (blocked) {
                blockedContacts.add(contact)
            } else {
                contacts.add(contact)
            }
        }

        return ContactSnapshotData(
            serverTimeMs = data.safeLong("serverTimeMs", 0L),
            pendingCount = data.safeLong("pendingCount", 0L),
            contacts = contacts,
            groups = groups,
            blockedContacts = blockedContacts
        )
    }

    fun parseContactRequests(data: JSONObject): List<ContactRequestUi> {
        val arr = data.optJSONArray("requests") ?: return emptyList()
        val out = ArrayList<ContactRequestUi>(arr.length())
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            val reqId = obj.safeString("requestID")
            if (reqId.isEmpty()) continue
            val fromId = obj.safeString("fromUserID")
            val fromProf = obj.optJSONObject("fromProfile")
            val name = fromProf?.safeString("nickname")?.ifBlank { fromProf.safeString("account") }
                ?.ifBlank { fromId } ?: fromId
            val dept = fromProf?.safeStringList("departmentNames")?.firstOrNull().orEmpty()
            val title = fromProf?.safeString("jobTitle").orEmpty()
            val deptAndTitle = listOf(dept, title).filter { it.isNotBlank() }.joinToString(" · ")
            val status = obj.opt("status") as? Number
            if (status?.toDouble() == 0.0) {
                out.add(
                    ContactRequestUi(
                        requestId = reqId,
                        fromUserId = fromId,
                        name = name,
                        shortName = name.firstOrNull()?.uppercaseChar()?.toString() ?: "?",
                        departmentAndTitle = deptAndTitle.ifBlank { AppStrings.get(S.net_default_external_contact) },
                        greeting = obj.safeString("greeting").ifBlank { AppStrings.get(S.net_default_contact_request_greeting) },
                        avatarColorHex = avatarColorForIdentity(fromId),
                        accepted = false
                    )
                )
            }
        }
        return out
    }

    fun parseOrgTree(data: JSONObject): OrgTreeData {
        val deptsArr = data.optJSONArray("departments") ?: JSONArray()
        val depts = ArrayList<OrgDepartmentUi>(deptsArr.length())
        for (i in 0 until deptsArr.length()) {
            val d = deptsArr.optJSONObject(i) ?: continue
            val deptId = d.safeString("deptID")
            if (deptId.isNotEmpty()) {
                depts.add(
                    OrgDepartmentUi(
                        deptId = deptId,
                        parentId = d.safeString("parentID"),
                        name = d.safeString("name"),
                        path = d.safeString("ancestorPath").ifBlank { d.safeString("name") },
                        descendantMemberCount = d.safeLong("descendantMemberCount", -1L),
                        sortOrder = d.optInt("sortOrder", i)
                    )
                )
            }
        }
        return OrgTreeData(
            treeVersion = data.safeLong("treeVersion", 0L),
            notModified = data.optBoolean("notModified", false),
            memberVisibility = data.safeString("memberVisibility"),
            departments = depts
        )
    }

    fun parseDeptMembersPage(data: JSONObject): DeptMembersPage {
        val restricted = data.optBoolean("restricted", false)
        val arr = data.optJSONArray("members") ?: return DeptMembersPage(emptyList(), restricted)
        val out = ArrayList<ContactUi>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i) ?: continue
            val prof = item.optJSONObject("profile") ?: continue
            out.add(parseUserProfileAsContact(prof))
        }
        return DeptMembersPage(members = out, restricted = restricted, receivedCount = arr.length(), total = data.optLong("total", -1L))
    }

    fun parseDeptMembers(data: JSONObject): List<ContactUi> =
        parseDeptMembersPage(data).members

    fun parseDirectoryUsers(data: JSONObject): List<ContactUi> {
        val arr = data.optJSONArray("users") ?: return emptyList()
        val out = ArrayList<ContactUi>(arr.length())
        for (i in 0 until arr.length()) {
            val prof = arr.optJSONObject(i) ?: continue
            out.add(parseUserProfileAsContact(prof))
        }
        return out
    }

    fun parseCallSession(obj: JSONObject): CallSessionUi = CallSessionUi(
        callId = obj.safeString("callID"),
        mode = CallMode.fromWire(obj.safeString("mode")),
        mediaType = CallMediaType.fromWire(obj.safeString("mediaType")),
        callerUserId = obj.safeString("callerUserID"),
        callerNickname = obj.safeString("callerNickname"),
        calleeUserId = obj.safeString("calleeUserID"),
        calleeNickname = obj.safeString("calleeNickname"),
        meetingId = obj.safeString("meetingID"),
        meetingTitle = obj.safeString("meetingTitle"),
        participantCount = obj.optInt("participantCount", 0),
        e2eeRequired = obj.opt("e2eeRequired") as? Boolean,
        state = CallSessionState.fromWire(obj.safeString("state")),
        createdAtMs = obj.safeLong("createdAtMs", 0L),
        expiresAtMs = obj.safeLong("expiresAtMs", 0L),
        keyOffer = obj.safeString("keyOffer"),
        keyRoomSid = obj.safeString("keyRoomSID"),
    )

    fun parseAcceptCallResponse(data: JSONObject): CallAcceptedPayload {
        val sessObj = data.optJSONObject("session") ?: JSONObject()
        val session = parseCallSession(sessObj)
        val lkObj = data.optJSONObject("liveKit")
        val liveKit = lkObj?.let { parseLiveKitCredentials(data, session.meetingId.ifBlank { it.safeString("meetingID") }) }
        return CallAcceptedPayload(session = session, liveKit = liveKit)
    }

    fun formatMeetingTimeRange(startSec: Long, durationSec: Long): String {
        if (startSec <= 0L) return AppStrings.get(S.net_time_range_instant)
        val fmt = SimpleDateFormat("MM-dd HH:mm", AppLocale.localeFor())
        val startStr = fmt.format(Date(startSec * 1000L))
        return if (durationSec > 0L) {
            AppStrings.get(S.net_time_range_with_duration, startStr, durationSec / 60L)
        } else {
            startStr
        }
    }

    fun parseGuildSnapshot(obj: JSONObject) = GuildJsonParsers.parseGuildSnapshot(obj)
    fun parseJoinedGuildList(data: JSONObject) = GuildJsonParsers.parseJoinedGuildList(data)
    fun parseGuildChannel(obj: JSONObject) = GuildJsonParsers.parseGuildChannel(obj)
    fun parseVoiceMemberState(obj: JSONObject) = GuildJsonParsers.parseVoiceMemberState(obj)
    fun parseGuildMemberList(data: JSONObject) = GuildJsonParsers.parseGuildMemberList(data)
    fun parseChannelMessage(obj: JSONObject) = GuildJsonParsers.parseChannelMessage(obj)
    fun parseChannelMessagePage(data: JSONObject) = GuildJsonParsers.parseChannelMessagePage(data)
    fun parseDmThread(obj: JSONObject) = GuildJsonParsers.parseDmThread(obj)
    fun parseDmThreadList(data: JSONObject) = GuildJsonParsers.parseDmThreadList(data)
    fun parseDmMessage(obj: JSONObject) = GuildJsonParsers.parseDmMessage(obj)
    fun parseDmMessagePage(data: JSONObject) = GuildJsonParsers.parseDmMessagePage(data)
    fun parseGuildTemplatesCatalog(rawJson: String) = GuildJsonParsers.parseGuildTemplatesCatalog(rawJson)
}
