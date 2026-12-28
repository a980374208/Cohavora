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

  public static buildUserEventsWebSocketUrl(httpBaseUrl: string, sinceSeq: number): string {
    return BusinessNativeBridge.endpointBuildWsUrl(httpBaseUrl, sinceSeq);
  }
}
