// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class PresenceStatus(val wire: String) {
    Online("online"),
    Away("away"),
    InMeeting("in_meeting"),
    Busy("busy"),
    Offline("offline");

    val labelRef: AppStringRef
        get() = when (this) {
            Online -> S.model_presence_online
            Away -> S.model_presence_away
            InMeeting -> S.model_presence_in_meeting
            Busy -> S.model_presence_busy
            Offline -> S.model_presence_offline
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(wire: String?): PresenceStatus = when (wire?.trim()?.lowercase()) {
            "in_meeting" -> InMeeting
            "online" -> Online
            "away" -> Away
            "busy" -> Busy
            else -> Offline
        }
    }
}

data class UserPresenceItem(
    val userId: String,
    val status: PresenceStatus,
    val meetingId: String = "",
    val updatedAtMs: Long = 0L
)

data class ContactGroupUi(
    val groupId: String,
    val name: String,
    val sortOrder: Int = 0
)

data class ContactUi(
    val userId: String,
    val name: String,
    val shortName: String,
    val department: String,
    val title: String,
    val status: PresenceStatus,
    val statusDetail: String,
    val groupId: String,
    val starred: Boolean,
    val personalMeetingCode: String,
    val email: String,
    val avatarColorHex: Long,
    val groupIds: List<String> = listOf(groupId),
    val remark: String = "",
    val signature: String = "",
    val phone: String = "",
    val account: String = "",
    val employeeNo: String = "",
    val isBlocked: Boolean = false,
    val isIntimate: Boolean = false
)

data class UserProfileDetail(
    val userId: String = "",
    val account: String = "",
    val nickname: String = "",
    val signature: String = "",
    val email: String = "",
    val phone: String = "",
    val jobTitle: String = "",
    val departmentNames: List<String> = emptyList()
)

data class ContactRequestUi(
    val requestId: String,
    val name: String,
    val shortName: String,
    val departmentAndTitle: String,
    val greeting: String,
    val avatarColorHex: Long,
    val accepted: Boolean = false,
    val fromUserId: String = ""
)

data class OrgDepartmentUi(
    val deptId: String,
    val name: String,
    val path: String,
    val memberIds: List<String> = emptyList(),
    val parentId: String = "",
    val descendantMemberCount: Long = -1L,
    val sortOrder: Int = 0
)

data class DeptMembersPage(
    val members: List<ContactUi> = emptyList(),
    val restricted: Boolean = false,
    val receivedCount: Int = members.size,
    val total: Long = -1L
)

data class ContactSnapshotData(
    val serverTimeMs: Long = 0L,
    val pendingCount: Long = 0L,
    val contacts: List<ContactUi> = emptyList(),
    val groups: List<ContactGroupUi> = emptyList(),
    val blockedContacts: List<ContactUi> = emptyList()
)

data class OrgTreeData(
    val treeVersion: Long = 0L,
    val notModified: Boolean = false,
    val memberVisibility: String = "",
    val departments: List<OrgDepartmentUi> = emptyList()
)

enum class EventStreamConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Reconnecting;

    val labelRef: AppStringRef
        get() = when (this) {
            Disconnected -> S.model_stream_disconnected
            Connecting -> S.model_stream_connecting
            Connected -> S.model_stream_connected
            Reconnecting -> S.model_stream_reconnecting
        }

    val label: String
        get() = AppStrings.get(labelRef)
}
