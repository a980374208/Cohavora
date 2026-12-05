// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

/**
 * REST and WS endpoints strictly aligned with desktop src/net/openmeeting_http_client.cpp and src/net/user_event_stream_client.cpp.
 */
object OpenMeetingEndpoints {
    const val LOGIN = "/user/login"
    const val LOGOUT = "/user/logout"
    const val REGISTER = "/admin/user/register"
    const val USER_GET_PROFILE = "/user/get_profile"
    const val USER_UPDATE_PROFILE = "/user/update_profile"

    const val CREATE_IMMEDIATE_MEETING = "/meeting/create_immediate_meeting"
    const val JOIN_MEETING = "/meeting/join_meeting"
    const val GET_MEETING_TOKEN = "/meeting/get_meeting_token"
    const val GET_MEETINGS = "/meeting/get_meetings"
    const val GET_MEETING = "/meeting/get_meeting"
    const val BOOK_MEETING = "/meeting/book_meeting"
    const val UPDATE_MEETING = "/meeting/update_meeting"
    const val CANCEL_MEETING = "/meeting/cancel_meeting"
    const val END_MEETING = "/meeting/end_meeting"
    const val LEAVE_MEETING = "/meeting/leave_meeting"
    const val SET_MEETING_HOST = "/meeting/set_meeting_host_info"
    const val REMOVE_PARTICIPANTS = "/meeting/remove_participants"
    const val REQUEST_AGENT_TOKEN = "/meeting/request_agent_token"
    const val GET_AGENT_STATUS = "/meeting/get_agent_status"

    const val DIRECTORY_SEARCH = "/directory/search"
    const val DIRECTORY_GET_ORG_TREE = "/directory/get_org_tree"
    const val DIRECTORY_GET_DEPT_MEMBERS = "/directory/get_dept_members"

    const val CONTACT_SYNC_SNAPSHOT = "/contact/sync_snapshot"
    const val CONTACT_UPSERT_RELATION = "/contact/upsert_relation"
    const val CONTACT_REMOVE_RELATION = "/contact/remove_relation"
    const val CONTACT_MANAGE_GROUP = "/contact/manage_group"
    const val CONTACT_SEND_REQUEST = "/contact/send_request"
    const val CONTACT_HANDLE_REQUEST = "/contact/handle_request"
    const val CONTACT_LIST_REQUESTS = "/contact/list_requests"

    const val CALL_START = "/call/start"
    const val CALL_ACCEPT = "/call/accept"
    const val CALL_REJECT = "/call/reject"
    const val CALL_CANCEL = "/call/cancel"

    fun buildUserEventsWebSocketUrl(httpBaseUrl: String, sinceSeq: Long): String {
        val trimmed = httpBaseUrl.trim().trimEnd('/')
        if (trimmed.isEmpty()) return ""
        val wsBase = when {
            trimmed.startsWith("https://", ignoreCase = true) ->
                "wss://" + trimmed.substring("https://".length)
            trimmed.startsWith("http://", ignoreCase = true) ->
                "ws://" + trimmed.substring("http://".length)
            trimmed.startsWith("wss://", ignoreCase = true) || trimmed.startsWith("ws://", ignoreCase = true) ->
                trimmed
            else -> return ""
        }
        return if (sinceSeq > 0L) "$wsBase/ws/events?since_seq=$sinceSeq" else "$wsBase/ws/events"
    }
}
