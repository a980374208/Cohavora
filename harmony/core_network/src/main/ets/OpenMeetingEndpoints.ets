// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge } from 'core_kernel';

export class OpenMeetingEndpoints {
  public static readonly LOGIN: string = '/user/login';
  public static readonly GUEST_LOGIN: string = '/user/guest_login';
  public static readonly LOGOUT: string = '/user/logout';
  public static readonly REGISTER: string = '/admin/user/register';
  public static readonly USER_GET_PROFILE: string = '/user/get_profile';
  public static readonly USER_UPDATE_PROFILE: string = '/user/update_profile';
  public static readonly USER_UPDATE_PASSWORD: string = '/user/update_user_password';
  public static readonly USER_REFRESH_TOKEN: string = '/user/refresh_token';
  public static readonly USER_SESSIONS: string = '/user/sessions';
  public static readonly USER_REVOKE_SESSION: string = '/user/revoke_session';
  public static readonly USER_REGISTER_PUSH_TOKEN: string = '/user/register_push_token';
  public static readonly USER_UNREGISTER_PUSH_TOKEN: string = '/user/unregister_push_token';

  public static readonly CREATE_IMMEDIATE_MEETING: string = '/meeting/create_immediate_meeting';
  public static readonly JOIN_MEETING: string = '/meeting/join_meeting';
  public static readonly GET_MEETING_TOKEN: string = '/meeting/get_meeting_token';
  public static readonly GET_MEETINGS: string = '/meeting/get_meetings';
  public static readonly GET_MEETING: string = '/meeting/get_meeting';
  public static readonly BOOK_MEETING: string = '/meeting/book_meeting';
  public static readonly UPDATE_MEETING: string = '/meeting/update_meeting';
  public static readonly END_MEETING: string = '/meeting/end_meeting';
  public static readonly LEAVE_MEETING: string = '/meeting/leave_meeting';
  public static readonly SET_MEETING_HOST: string = '/meeting/set_meeting_host_info';
  public static readonly REMOVE_PARTICIPANTS: string = '/meeting/remove_participants';
  public static readonly REQUEST_AGENT_TOKEN: string = '/meeting/request_agent_token';
  public static readonly GET_AGENT_STATUS: string = '/meeting/get_agent_status';

  public static readonly DIRECTORY_SEARCH: string = '/directory/search';
  public static readonly DIRECTORY_GET_ORG_TREE: string = '/directory/get_org_tree';
  public static readonly DIRECTORY_GET_DEPT_MEMBERS: string = '/directory/get_dept_members';

  public static readonly CONTACT_SYNC_SNAPSHOT: string = '/contact/sync_snapshot';
  public static readonly CONTACT_UPSERT_RELATION: string = '/contact/upsert_relation';
  public static readonly CONTACT_REMOVE_RELATION: string = '/contact/remove_relation';
  public static readonly CONTACT_MANAGE_GROUP: string = '/contact/manage_group';
  public static readonly CONTACT_SEND_REQUEST: string = '/contact/send_request';
  public static readonly CONTACT_HANDLE_REQUEST: string = '/contact/handle_request';
  public static readonly CONTACT_LIST_REQUESTS: string = '/contact/list_requests';

  public static readonly CALL_START: string = '/call/start';
  public static readonly CALL_ACCEPT: string = '/call/accept';
  public static readonly CALL_REJECT: string = '/call/reject';
  public static readonly CALL_CANCEL: string = '/call/cancel';
  public static readonly CALL_ACTIVE: string = '/call/active';

  public static readonly GUILD_LIST_JOINED: string = '/guild/list_joined';
  public static readonly GUILD_CREATE: string = '/guild/create';
  public static readonly GUILD_JOIN_BY_INVITE: string = '/guild/join_by_invite';
  public static readonly GUILD_LEAVE: string = '/guild/leave';
  public static readonly GUILD_UPDATE: string = '/guild/update';
  public static readonly GUILD_DELETE: string = '/guild/delete';
  public static readonly GUILD_KICK_MEMBER: string = '/guild/kick_member';
  public static readonly GUILD_CREATE_INVITE: string = '/guild/create_invite';
  public static readonly GUILD_LIST_MEMBERS: string = '/guild/list_members';
  public static readonly GUILD_UPDATE_MEMBER_ROLES: string = '/guild/update_member_roles';
  public static readonly GUILD_UPSERT_ROLE: string = '/guild/upsert_role';
  public static readonly GUILD_DELETE_ROLE: string = '/guild/delete_role';
  public static readonly GUILD_LIST_BANS: string = '/guild/list_bans';
  public static readonly GUILD_BAN_MEMBER: string = '/guild/ban_member';
  public static readonly GUILD_UNBAN_MEMBER: string = '/guild/unban_member';
  public static readonly GUILD_KICK_VOICE_MEMBER: string = '/guild/kick_voice_member';
  public static readonly GUILD_CREATE_CHANNEL: string = '/guild/create_channel';
  public static readonly GUILD_UPDATE_CHANNEL: string = '/guild/update_channel';
  public static readonly GUILD_DELETE_CHANNEL: string = '/guild/delete_channel';
  public static readonly GUILD_SET_PREF: string = '/guild/set_pref';
  public static readonly GUILD_JOIN_VOICE: string = '/guild/join_voice';
  public static readonly GUILD_UPDATE_VOICE_STATE: string = '/guild/update_voice_state';
  public static readonly GUILD_LEAVE_VOICE: string = '/guild/leave_voice';
  public static readonly MEDIA_UPLOAD: string = '/media/upload';

  public static readonly CHANNEL_MSG_HISTORY: string = '/channel_msg/history';
  public static readonly CHANNEL_MSG_SEND: string = '/channel_msg/send';
  public static readonly CHANNEL_MSG_REACT: string = '/channel_msg/react';
  public static readonly CHANNEL_MSG_PIN: string = '/channel_msg/pin';
  public static readonly CHANNEL_MSG_DELETE: string = '/channel_msg/delete';
  public static readonly CHANNEL_MSG_SEARCH: string = '/channel_msg/search';

  public static readonly DM_LIST_THREADS: string = '/dm/list_threads';
  public static readonly DM_OPEN_THREAD: string = '/dm/open_thread';
  public static readonly DM_HISTORY: string = '/dm/history';
  public static readonly DM_SEND: string = '/dm/send';

  public static buildUserEventsWebSocketUrl(httpBaseUrl: string, sinceSeq: number): string {
    return BusinessNativeBridge.endpointBuildWsUrl(httpBaseUrl, sinceSeq);
  }
}
