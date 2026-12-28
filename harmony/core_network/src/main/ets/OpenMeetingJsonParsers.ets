// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import {
  ActiveSessionInfo,
  AuthSession,
  CallInviteMessage,
  CallType,
  ContactDirectorySnapshot,
  ContactPresenceEntry,
  ContactUser,
  FriendRequestItem,
  FriendRequestStatus,
  GroupInfo,
  MeetingRecordItem,
  MeetingRecordStatus,
  MeetingScheduleCatalog,
  OrgDepartment,
  OrgMember,
  OrgTreeModel,
  RefreshTokenResult,
  ScheduledMeetingItem,
  UserPresenceStatus,
  UserProfile,
  createEmptyOrgTree
} from 'core_model';

export interface LiveKitJoinCredentials {
  meetingId: string;
  meetingNumber: string;
  title: string;
  livekitUrl: string;
  livekitToken: string;
  hostUserId: string;
  e2eeRequired: boolean;
  e2eeRequiredConfirmed?: boolean | null;
}

export interface DeptMembersPageResult {
  members: Array<ContactUser>;
  restricted: boolean;
  total: number;
  receivedCount: number;
}

export interface AgentTokenResult {
  conflict: boolean;
  credentials: LiveKitJoinCredentials | null;
}

export interface AgentExistingInfo {
  ownerUserId: string;
  role: string;
  state: string;
  targetLanguage: string;
}

export interface AgentStatusResult {
  meetingId: string;
  hasOnlineAgent: boolean;
  agents: Array<AgentExistingInfo>;
}

export class JsonFieldReader {
  public static asRecord(val: Object | null | undefined): Record<string, Object> | null {
    if (val === null || val === undefined || typeof val !== 'object' || Array.isArray(val)) {
      return null;
    }
    return val as Record<string, Object>;
  }

  public static parseRecord(text: string): Record<string, Object> | null {
    try {
      const obj: Object | null = JSON.parse(text);
      return JsonFieldReader.asRecord(obj);
    } catch (err) {
      CohavoraLogger.warn('OpenMeetingJson', 'parseRecord', err as Object);
      return null;
    }
  }

  public static parseArray(text: string): Array<Object> {
    try {
      const parsed: Object | null = JSON.parse(text);
      if (Array.isArray(parsed)) {
        return parsed as Array<Object>;
      }
      return [];
    } catch (err) {
      CohavoraLogger.warn('OpenMeetingJson', 'parseArray', err as Object);
      return [];
    }
  }

  public static str(rec: Record<string, Object>, key: string, fallback: string = ''): string {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    return String(val);
  }

  public static num(rec: Record<string, Object>, key: string, fallback: number = 0): number {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    const parsed: number = Number(val);
    return Number.isFinite(parsed) ? parsed : fallback;
  }

  public static bool(rec: Record<string, Object>, key: string, fallback: boolean = false): boolean {
    const parsed: boolean | null = JsonFieldReader.optBool(rec, key);
    return parsed !== null ? parsed : fallback;
  }

  public static optBool(rec: Record<string, Object>, key: string): boolean | null {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return null;
    }
    if (typeof val === 'boolean') {
      return val;
    }
    const s: string = String(val).trim().toLowerCase();
    if (s === 'true' || s === '1') {
      return true;
    }
    if (s === 'false' || s === '0') {
      return false;
    }
    return null;
  }

  public static obj(rec: Record<string, Object>, key: string): Record<string, Object> | null {
    const val: Object | undefined = rec[key];
    return JsonFieldReader.asRecord(val);
  }

  public static arr(rec: Record<string, Object>, key: string): Array<Object> {
    const val: Object | undefined = rec[key];
    if (Array.isArray(val)) {
      return val as Array<Object>;
    }
    return [];
  }

  public static strList(rec: Record<string, Object>, key: string): Array<string> {
    const items: Array<Object> = JsonFieldReader.arr(rec, key);
    const out: Array<string> = [];
    for (let i: number = 0; i < items.length; i++) {
      const s: string = String(items[i] ?? '').trim();
      if (s.length > 0) {
        out.push(s);
      }
    }
    return out;
  }
}

export class OpenMeetingJsonParsers {
  private static sessionField(data: Record<string, Object>, name: string): string {
    const value: Object | undefined = data[name];
    return typeof value === 'string' && value.trim().length > 0 ? value : '';
  }

  public static parseAuthSession(
    data: Record<string, Object>,
    serverBaseUrl: string,
    allowHttpCleartext: boolean,
    accountFallback: string = ''
  ): AuthSession | null {
    const accessToken: string = OpenMeetingJsonParsers.sessionField(data, 'accessToken');
    const refreshToken: string = OpenMeetingJsonParsers.sessionField(data, 'refreshToken');
    const sessionId: string = OpenMeetingJsonParsers.sessionField(data, 'sessionID');
    const chatToken: string = JsonFieldReader.str(data, 'chatToken', accessToken);
    const userId: string = OpenMeetingJsonParsers.sessionField(data, 'userID');
    if (!accessToken || !refreshToken || !sessionId || !userId) {
      return null;
    }
    const nowMs: number = Date.now();
    const serverTimeMs: number = JsonFieldReader.num(data, 'serverTimeMs', 0);
    const accessExpMs: number = JsonFieldReader.num(
      data,
      'accessTokenExpiresAtMs',
      JsonFieldReader.num(data, 'expiresAtMs', 0)
    );
    const initialSessions: Array<ActiveSessionInfo> = OpenMeetingJsonParsers.parseActiveSessionArray(
      JsonFieldReader.arr(data, 'activeSessions')
    );
    return {
      serverBaseUrl: serverBaseUrl,
      userId: userId,
      account: JsonFieldReader.str(data, 'account', accountFallback),
      imToken: accessToken,
      chatToken: chatToken,
      nickname: JsonFieldReader.str(data, 'nickname', userId),
      faceUrl: JsonFieldReader.str(data, 'faceURL'),
      expiresAtMs: accessExpMs,
      allowHttpCleartext: allowHttpCleartext,
      refreshToken: refreshToken,
      sessionId: sessionId,
      tokenVersion: JsonFieldReader.num(data, 'tokenVersion', 0),
      accessIssuedAtMs: serverTimeMs > 0 ? serverTimeMs : nowMs,
      accessTokenExpiresAtMs: accessExpMs,
      refreshTokenExpiresAtMs: JsonFieldReader.num(data, 'refreshTokenExpiresAtMs', 0),
      serverClockOffsetMs: serverTimeMs > 0 ? serverTimeMs - nowMs : 0,
      initialActiveSessions: initialSessions,
      isGuest: JsonFieldReader.optBool(data, 'isGuest') === true || userId.startsWith('guest_'),
      isLocalOnlyGuest: false
    };
  }

  public static parseActiveSessionInfo(rec: Record<string, Object>): ActiveSessionInfo {
    const parsedOnline: boolean | null = JsonFieldReader.optBool(rec, 'online');
    return {
      sessionId: OpenMeetingJsonParsers.sessionField(rec, 'sessionID'),
      deviceId: OpenMeetingJsonParsers.sessionField(rec, 'deviceID'),
      deviceName: JsonFieldReader.str(rec, 'deviceName'),
      appVersion: JsonFieldReader.str(rec, 'appVersion'),
      platform: JsonFieldReader.str(rec, 'platform'),
      platformGroup: JsonFieldReader.str(rec, 'platformGroup'),
      createdAtMs: JsonFieldReader.num(rec, 'createdAtMs', 0),
      lastActiveAtMs: JsonFieldReader.num(rec, 'lastActiveAtMs', 0),
      isCurrent: JsonFieldReader.bool(rec, 'isCurrent', false),
      online: parsedOnline !== null ? parsedOnline : true
    };
  }

  public static parseActiveSessionArray(items: Array<Object>): Array<ActiveSessionInfo> {
    const out: Array<ActiveSessionInfo> = [];
    for (let i: number = 0; i < items.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(items[i]);
      if (rec !== null) {
        const info: ActiveSessionInfo = OpenMeetingJsonParsers.parseActiveSessionInfo(rec);
        if (info.sessionId.length > 0) {
          out.push(info);
        }
      }
    }
    return out;
  }

  public static parseRefreshTokenResult(data: Record<string, Object>): RefreshTokenResult | null {
    const accessToken: string = OpenMeetingJsonParsers.sessionField(data, 'accessToken');
    const refreshToken: string = OpenMeetingJsonParsers.sessionField(data, 'refreshToken');
    const sessionId: string = OpenMeetingJsonParsers.sessionField(data, 'sessionID');
    if (!accessToken || !refreshToken || !sessionId) {
      return null;
    }
    return {
      accessToken: accessToken,
      refreshToken: refreshToken,
      sessionId: sessionId,
      tokenVersion: JsonFieldReader.num(data, 'tokenVersion', 0),
      accessTokenExpiresAtMs: JsonFieldReader.num(data, 'accessTokenExpiresAtMs', 0),
      refreshTokenExpiresAtMs: JsonFieldReader.num(data, 'refreshTokenExpiresAtMs', 0),
      serverTimeMs: JsonFieldReader.num(data, 'serverTimeMs', 0)
    };
  }

  public static parseUserProfile(data: Record<string, Object>): UserProfile {
    const userObj: Record<string, Object> =
      JsonFieldReader.obj(data, 'profile') ?? {};
    const deptNames: Array<string> = JsonFieldReader.strList(userObj, 'departmentNames');
    const deptFallback: string = deptNames.length > 0 ? deptNames[0] : '';
    return {
      userId: JsonFieldReader.str(userObj, 'userID'),
      account: JsonFieldReader.str(userObj, 'account'),
      nickname: JsonFieldReader.str(userObj, 'nickname'),
      faceUrl: JsonFieldReader.str(userObj, 'avatarURL'),
      phoneNumber: JsonFieldReader.str(userObj, 'phone'),
      email: JsonFieldReader.str(userObj, 'email'),
      departmentName: deptFallback,
      position: JsonFieldReader.str(userObj, 'jobTitle'),
      signature: JsonFieldReader.str(userObj, 'signature'),
      personalMeetingId: JsonFieldReader.str(userObj, 'personalMeetingID')
    };
  }

  public static parseLiveKitCredentials(
    data: Record<string, Object>,
    fallbackMeetingId: string = ''
  ): LiveKitJoinCredentials {
    const lk: Record<string, Object> = JsonFieldReader.obj(data, 'liveKit') ?? {};
    const detailObj: Record<string, Object> | null = JsonFieldReader.obj(data, 'detail');
    const infoObj: Record<string, Object> | null =
      detailObj !== null ? JsonFieldReader.obj(detailObj, 'info') : null;
    const sysGen: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'systemGenerated') : null;
    const creatorDef: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'creatorDefinedMeeting') : null;

    let meetingId: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'meetingID').trim() : '';
    if (meetingId.length === 0) {
      meetingId = JsonFieldReader.str(data, 'meetingID').trim();
    }
    if (meetingId.length === 0) {
      meetingId = JsonFieldReader.str(lk, 'meetingID').trim();
    }
    if (meetingId.length === 0) {
      meetingId = fallbackMeetingId;
    }
    const meetingNumber: string = meetingId;
    const title: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'title') : '';
    let hostUserId: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'hostUserID') : '';
    if (hostUserId.length === 0 && sysGen !== null) {
      hostUserId = JsonFieldReader.str(sysGen, 'creatorUserID');
    }

    const callSession = JsonFieldReader.obj(data, 'session');
    let e2eeConfirmed: boolean | null = JsonFieldReader.optBool(lk, 'e2eeRequired');
    if (e2eeConfirmed === null && callSession !== null) {
      e2eeConfirmed = JsonFieldReader.optBool(callSession, 'e2eeRequired');
    }
    if (e2eeConfirmed === null) {
      e2eeConfirmed = JsonFieldReader.optBool(data, 'e2eeRequired');
    }
    if (e2eeConfirmed === null && detailObj !== null) {
      e2eeConfirmed = JsonFieldReader.optBool(detailObj, 'e2eeRequired');
    }
    if (e2eeConfirmed === null && infoObj !== null) {
      e2eeConfirmed = JsonFieldReader.optBool(infoObj, 'e2eeRequired');
    }

    return {
      meetingId: meetingId,
      meetingNumber: meetingNumber,
      title: title,
      livekitUrl: JsonFieldReader.str(lk, 'url'),
      livekitToken: JsonFieldReader.str(lk, 'token'),
      hostUserId: hostUserId,
      e2eeRequired: e2eeConfirmed === true,
      e2eeRequiredConfirmed: e2eeConfirmed
    };
  }

  public static parseScheduledMeeting(item: Record<string, Object>): ScheduledMeetingItem {
    const infoObj: Record<string, Object> | null = JsonFieldReader.obj(item, 'info');
    const creatorDef: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'creatorDefinedMeeting') : null;
    const sysGen: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'systemGenerated') : null;

    const rawStatus: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'status') : '';
    let status: MeetingRecordStatus = MeetingRecordStatus.UNKNOWN;
    if (rawStatus === 'Scheduled') {
      status = MeetingRecordStatus.SCHEDULED;
    } else if (rawStatus === 'In-Progress') {
      status = MeetingRecordStatus.IN_PROGRESS;
    } else if (rawStatus === 'Completed') {
      status = MeetingRecordStatus.ENDED;
    }
    const meetingId: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'meetingID').trim() : '';
    const title: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'title', 'Cohavora Meeting') : '';
    const creatorId: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'creatorUserID') : '';
    const hostUserId: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'hostUserID', creatorId) : creatorId;
    const hostName: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'creatorNickname') : '';
    const start: number = sysGen !== null ? JsonFieldReader.num(sysGen, 'startTime') : 0;
    const scheduled: number = creatorDef !== null ? JsonFieldReader.num(creatorDef, 'scheduledTime') : 0;
    const startTimeMs: number = (start > 0 ? start : scheduled) * 1000;
    const duration: number = creatorDef !== null ? JsonFieldReader.num(creatorDef, 'meetingDuration') : 0;
    const durationMin: number = duration > 0 ? Math.max(1, Math.round(duration / 60)) : 60;
    const pwd: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'password') : '';
    const hasPwd: boolean =
      pwd.length > 0 ||
      (creatorDef !== null && JsonFieldReader.bool(creatorDef, 'hasPassword', false)) ||
      (infoObj !== null && JsonFieldReader.bool(infoObj, 'hasPassword', false)) ||
      JsonFieldReader.bool(item, 'hasPassword', false);
    const repeatObj: Record<string, Object> | null = JsonFieldReader.obj(item, 'repeatInfo');
    const repeatType: string = repeatObj !== null
      ? JsonFieldReader.str(repeatObj, 'repeatType', 'None')
      : 'None';
    let e2eeConfirmed: boolean | null = JsonFieldReader.optBool(item, 'e2eeRequired');
    if (e2eeConfirmed === null && infoObj !== null) {
      e2eeConfirmed = JsonFieldReader.optBool(infoObj, 'e2eeRequired');
    }
    if (e2eeConfirmed === null && creatorDef !== null) {
      e2eeConfirmed = JsonFieldReader.optBool(creatorDef, 'e2eeRequired');
    }
    const e2eeEnabled: boolean = e2eeConfirmed === true;
    const inviteeIds: Array<string> = JsonFieldReader.strList(item, 'inviteeUserIDs');

    return {
      meetingId: meetingId,
      meetingNumber: meetingId,
      title: title,
      hostUserId: hostUserId,
      hostName: hostName,
      startTimeMs: startTimeMs,
      durationMinutes: durationMin,
      status: status,
      hasPassword: hasPwd,
      participantIds: JsonFieldReader.strList(item, 'participantUserIDs'),
      canJoin: status === MeetingRecordStatus.SCHEDULED || status === MeetingRecordStatus.IN_PROGRESS,
      canCancel: status === MeetingRecordStatus.SCHEDULED && JsonFieldReader.bool(item, 'canCancel', true),
      isInstant: startTimeMs <= 0 || JsonFieldReader.bool(item, 'isInstant', false),
      repeatType: repeatType.length > 0 ? repeatType : 'None',
      password: pwd,
      e2eeConfirmed: e2eeConfirmed,
      e2eeEnabled: e2eeEnabled,
      e2eeRequired: e2eeEnabled,
      inviteeIds: inviteeIds
    };
  }

  public static parseMeetingCatalog(data: Record<string, Object>): MeetingScheduleCatalog {
    const upcoming: Array<ScheduledMeetingItem> = [];
    const recent: Array<ScheduledMeetingItem> = [];
    const records: Array<MeetingRecordItem> = [];

    const rawMeetings: Array<Object> = JsonFieldReader.arr(data, 'meetingDetails');
    for (let i: number = 0; i < rawMeetings.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawMeetings[i]);
      if (rec === null) {
        continue;
      }
      const parsed: ScheduledMeetingItem = OpenMeetingJsonParsers.parseScheduledMeeting(rec);
      if (parsed.meetingId.length === 0) continue;
      if (parsed.status === MeetingRecordStatus.ENDED || parsed.status === MeetingRecordStatus.CANCELLED) {
        recent.push(parsed);
      } else {
        upcoming.push(parsed);
      }
    }

    const rawRecords: Array<Object> = JsonFieldReader.arr(data, 'records');
    for (let i: number = 0; i < rawRecords.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawRecords[i]);
      if (rec === null) {
        continue;
      }
      records.push({
        recordId: JsonFieldReader.str(rec, 'recordID'),
        meetingId: JsonFieldReader.str(rec, 'meetingID'),
        title: JsonFieldReader.str(rec, 'title'),
        startTimeMs: JsonFieldReader.num(rec, 'startTimeMs'),
        endTimeMs: JsonFieldReader.num(rec, 'endTimeMs'),
        participantCount: JsonFieldReader.num(rec, 'participantCount'),
        summaryText: JsonFieldReader.str(rec, 'summaryText'),
        transcriptPath: JsonFieldReader.str(rec, 'transcriptPath'),
        recordingPath: JsonFieldReader.str(rec, 'recordingPath')
      });
    }

    return {
      upcomingMeetings: upcoming,
      recentMeetings: recent,
      meetingRecords: records,
      syncedAtMs: Date.now()
    };
  }

  public static parseContactSnapshot(data: Record<string, Object>): ContactDirectorySnapshot {
    const friends: Array<ContactUser> = [];
    const requests: Array<FriendRequestItem> = [];
    const groups: Array<GroupInfo> = [];

    const rawFriends: Array<Object> = JsonFieldReader.arr(data, 'contacts');
    for (let i: number = 0; i < rawFriends.length; i++) {
      const f: Record<string, Object> | null = JsonFieldReader.asRecord(rawFriends[i]);
      if (f === null) {
        continue;
      }
      const prof: Record<string, Object> | null = JsonFieldReader.obj(f, 'profile');
      const src: Record<string, Object> = prof ?? {};
      const uid: string = JsonFieldReader.str(f, 'targetUserID');
      if (uid.length === 0) continue;
      const deptNames: Array<string> = JsonFieldReader.strList(src, 'departmentNames');
      friends.push({
        userId: uid,
        nickname: JsonFieldReader.str(src, 'nickname'),
        remark: JsonFieldReader.str(f, 'remark'),
        faceUrl: JsonFieldReader.str(src, 'avatarURL'),
        phoneNumber: JsonFieldReader.str(src, 'phone'),
        email: JsonFieldReader.str(src, 'email'),
        departmentId: JsonFieldReader.strList(src, 'primaryDeptIDs')[0] ?? '',
        departmentName: deptNames.length > 0 ? deptNames[0] : '',
        position: JsonFieldReader.str(src, 'jobTitle'),
        isFriend: true,
        signature: JsonFieldReader.str(src, 'signature'),
        personalMeetingId: JsonFieldReader.str(src, 'personalMeetingID'),
        groupIds: JsonFieldReader.strList(f, 'groupIDs'),
        isBlocked: JsonFieldReader.bool(f, 'isBlocked', false),
        isFavorite: JsonFieldReader.bool(f, 'isFavorite', false)
      });
    }

    const rawGroups: Array<Object> = JsonFieldReader.arr(data, 'groups');
    for (let i: number = 0; i < rawGroups.length; i++) {
      const g: Record<string, Object> | null = JsonFieldReader.asRecord(rawGroups[i]);
      if (g === null) {
        continue;
      }
      groups.push({
        groupId: JsonFieldReader.str(g, 'groupID'),
        groupName: JsonFieldReader.str(g, 'name'),
        faceUrl: JsonFieldReader.str(g, 'faceURL'),
        ownerUserId: JsonFieldReader.str(g, 'ownerUserID'),
        memberCount: JsonFieldReader.num(g, 'memberCount'),
        introduction: JsonFieldReader.str(g, 'introduction'),
        notification: JsonFieldReader.str(g, 'notification')
      });
    }

    return {
      friends: friends,
      friendRequests: requests,
      groups: groups,
      syncedAtMs: Date.now()
    };
  }

  public static parseOrgTree(data: Record<string, Object>): OrgTreeModel {
    const rawDepts: Array<Object> = JsonFieldReader.arr(data, 'departments');
    if (rawDepts.length === 0) return createEmptyOrgTree();
    const flatDepts: Array<OrgDepartment> = [];
    const byId: Map<string, OrgDepartment> = new Map<string, OrgDepartment>();
    let memberTotal: number = 0;
    let hasFlatParents: boolean = false;
    for (let i: number = 0; i < rawDepts.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawDepts[i]);
      if (rec !== null) {
        const parsed: OrgDepartment = OpenMeetingJsonParsers.parseDepartment(rec);
        if (parsed.departmentId.length === 0) continue;
        flatDepts.push(parsed);
        if (parsed.departmentId.length > 0) {
          byId.set(parsed.departmentId, parsed);
        }
        if (parsed.parentDepartmentId.length > 0) {
          hasFlatParents = true;
        }
        memberTotal += parsed.memberCount;
      }
    }
    let rootDepts: Array<OrgDepartment> = flatDepts;
    if (hasFlatParents) {
      const roots: Array<OrgDepartment> = [];
      for (let i: number = 0; i < flatDepts.length; i++) {
        const dept: OrgDepartment = flatDepts[i];
        const parent: OrgDepartment | undefined =
          dept.parentDepartmentId.length > 0 ? byId.get(dept.parentDepartmentId) : undefined;
        if (parent !== undefined) {
          parent.childDepartments.push(dept);
        } else {
          roots.push(dept);
        }
      }
      rootDepts = roots;
    }
    return {
      rootDepartmentId: rootDepts.length > 0 ? rootDepts[0].departmentId : '',
      organizationName: JsonFieldReader.str(data, 'organizationName', 'Cohavora'),
      departments: rootDepts,
      totalMembers: JsonFieldReader.num(data, 'totalMembers', memberTotal),
      syncedAtMs: Date.now()
    };
  }

  private static parseDepartment(rec: Record<string, Object>): OrgDepartment {
    const childDepts: Array<OrgDepartment> = [];
    const rawChildren: Array<Object> = JsonFieldReader.arr(rec, 'children');
    for (let i: number = 0; i < rawChildren.length; i++) {
      const c: Record<string, Object> | null = JsonFieldReader.asRecord(rawChildren[i]);
      if (c !== null) {
        childDepts.push(OpenMeetingJsonParsers.parseDepartment(c));
      }
    }

    const members: Array<OrgMember> = [];
    const rawMembers: Array<Object> = JsonFieldReader.arr(rec, 'members');
    const deptId: string = JsonFieldReader.str(rec, 'deptID');
    const deptName: string = JsonFieldReader.str(rec, 'name');
    for (let i: number = 0; i < rawMembers.length; i++) {
      const m: Record<string, Object> | null = JsonFieldReader.asRecord(rawMembers[i]);
      if (m !== null) {
        const prof: Record<string, Object> | null = JsonFieldReader.obj(m, 'profile');
        const src: Record<string, Object> = prof !== null ? prof : m;
        members.push({
          userId: JsonFieldReader.str(src, 'userID'),
          account: JsonFieldReader.str(src, 'account'),
          nickname: JsonFieldReader.str(src, 'nickname'),
          faceUrl: JsonFieldReader.str(src, 'avatarURL'),
          departmentId: JsonFieldReader.str(m, 'deptID', deptId),
          departmentName: deptName,
          position: JsonFieldReader.str(src, 'jobTitle'),
          email: JsonFieldReader.str(src, 'email'),
          phoneNumber: JsonFieldReader.str(src, 'phone'),
          order: JsonFieldReader.num(m, 'sortOrder')
        });
      }
    }

    return {
      departmentId: deptId,
      parentDepartmentId: JsonFieldReader.str(rec, 'parentID'),
      name: deptName,
      order: JsonFieldReader.num(rec, 'sortOrder'),
      memberCount: JsonFieldReader.num(rec, 'memberCount', members.length),
      childDepartments: childDepts,
      members: members
    };
  }

  public static parseUserPresence(rec: Record<string, Object>): ContactPresenceEntry {
    const rawStatus: string = JsonFieldReader.str(rec, 'status', 'offline').toLowerCase();
    let status: UserPresenceStatus = UserPresenceStatus.OFFLINE;
    if (rawStatus === 'online') {
      status = UserPresenceStatus.ONLINE;
    } else if (rawStatus === 'in_meeting') {
      status = UserPresenceStatus.IN_MEETING;
    } else if (rawStatus === 'away') {
      status = UserPresenceStatus.BUSY;
    }
    return {
      userId: JsonFieldReader.str(rec, 'userID'),
      status: status,
      inMeetingId: JsonFieldReader.str(rec, 'meetingID'),
      platform: JsonFieldReader.str(rec, 'platform'),
      updatedAtMs: JsonFieldReader.num(rec, 'updatedAtMs', Date.now())
    };
  }

  public static parseCallInviteMessage(rec: Record<string, Object>): CallInviteMessage | null {
    const sessObj: Record<string, Object> = JsonFieldReader.obj(rec, 'session') ?? rec;
    const callId: string = JsonFieldReader.str(sessObj, 'callID');
    if (callId.length === 0) return null;
    const mode: string = JsonFieldReader.str(sessObj, 'mode');
    const mediaRaw: string = JsonFieldReader.str(sessObj, 'mediaType');
    let kind: CallType = CallType.UNKNOWN;
    if (mode === 'direct' || mode === 'meeting_invite') {
      if (mediaRaw === 'audio') kind = CallType.AUDIO;
      if (mediaRaw === 'video') kind = CallType.VIDEO;
    }
    const lk: Record<string, Object> | null = JsonFieldReader.obj(rec, 'liveKit');
    const roomName: string = JsonFieldReader.str(sessObj, 'meetingID') || (lk !== null ? JsonFieldReader.str(lk, 'meetingID') : '');
    const livekitUrl: string = lk !== null ? JsonFieldReader.str(lk, 'url') : '';
    const livekitToken: string = lk !== null ? JsonFieldReader.str(lk, 'token') : '';
    const created: number = JsonFieldReader.num(sessObj, 'createdAtMs');
    const expires: number = JsonFieldReader.num(sessObj, 'expiresAtMs');
    return {
      callId: callId,
      roomName: roomName,
      livekitUrl: livekitUrl,
      livekitToken: livekitToken,
      e2eeRequired: JsonFieldReader.bool(sessObj, 'e2eeRequired', false) ||
        JsonFieldReader.bool(rec, 'e2eeRequired', false) ||
        (lk !== null && JsonFieldReader.bool(lk, 'e2eeRequired', false)),
      callerUserId: JsonFieldReader.str(sessObj, 'callerUserID'),
      callerNickname: JsonFieldReader.str(sessObj, 'callerNickname'),
      callerFaceUrl: '',
      calleeUserId: JsonFieldReader.str(sessObj, 'calleeUserID'),
      calleeNickname: JsonFieldReader.str(sessObj, 'calleeNickname'),
      callType: kind,
      createdAtMs: created,
      timeoutSeconds: expires > created && created > 0 ? Math.ceil((expires - created) / 1000) : 35,
      endReason: JsonFieldReader.str(rec, 'reason', JsonFieldReader.str(sessObj, 'state')),
      isMeetingInvite: mode === 'meeting_invite',
      meetingTitle: JsonFieldReader.str(sessObj, 'meetingTitle'),
      keyOffer: JsonFieldReader.str(sessObj, 'keyOffer'),
      keyRoomSid: JsonFieldReader.str(sessObj, 'keyRoomSID'),
      expiresAtMs: expires
    };
  }

  public static parseUserProfileAsContact(
    profile: Record<string, Object>,
    remark: string = '',
    isFriend: boolean = false,
    fallbackDeptId: string = '',
    fallbackDeptName: string = ''
  ): ContactUser {
    const uid: string = JsonFieldReader.str(profile, 'userID');
    const deptNames: Array<string> = JsonFieldReader.strList(profile, 'departmentNames');
    const deptName: string = deptNames.length > 0 ? deptNames[0] : fallbackDeptName;
    return {
      userId: uid,
      account: JsonFieldReader.str(profile, 'account'),
      nickname: JsonFieldReader.str(profile, 'nickname', JsonFieldReader.str(profile, 'account', uid)),
      remark: remark,
      faceUrl: JsonFieldReader.str(profile, 'avatarURL'),
      phoneNumber: JsonFieldReader.str(profile, 'phone'),
      email: JsonFieldReader.str(profile, 'email'),
      departmentId: JsonFieldReader.strList(profile, 'primaryDeptIDs')[0] ?? fallbackDeptId,
      departmentName: deptName,
      position: JsonFieldReader.str(profile, 'jobTitle'),
      isFriend: isFriend,
      signature: JsonFieldReader.str(profile, 'signature'),
      personalMeetingId: JsonFieldReader.str(profile, 'personalMeetingID'),
      groupIds: JsonFieldReader.strList(profile, 'groupIDs'),
      isBlocked: false
    };
  }

  public static parseFriendRequestList(data: Record<string, Object>): Array<FriendRequestItem> {
    const raw: Array<Object> = JsonFieldReader.arr(data, 'requests');
    const out: Array<FriendRequestItem> = [];
    for (let i: number = 0; i < raw.length; i++) {
      const r: Record<string, Object> | null = JsonFieldReader.asRecord(raw[i]);
      if (r === null) {
        continue;
      }
      const reqId: string = JsonFieldReader.str(r, 'requestID');
      if (reqId.length === 0) {
        continue;
      }
      if (r['status'] !== 0) {
        continue;
      }
      const fromId: string = JsonFieldReader.str(r, 'fromUserID');
      const fromProf: Record<string, Object> | null = JsonFieldReader.obj(r, 'fromProfile');
      const profName: string = fromProf !== null
        ? JsonFieldReader.str(fromProf, 'nickname', JsonFieldReader.str(fromProf, 'account'))
        : '';
      const profFace: string = fromProf !== null
        ? JsonFieldReader.str(fromProf, 'avatarURL')
        : '';
      out.push({
        requestId: reqId,
        fromUserId: fromId,
        fromNickname: profName.length > 0 ? profName : fromId,
        fromFaceUrl: profFace,
        toUserId: JsonFieldReader.str(r, 'toUserID'),
        reqMsg: JsonFieldReader.str(r, 'greeting'),
        handleResult: FriendRequestStatus.PENDING,
        createdAtMs: JsonFieldReader.num(r, 'createdAtMs')
      });
    }
    return out;
  }

  public static parseDirectoryUsers(data: Record<string, Object>): Array<ContactUser> {
    const raw: Array<Object> = JsonFieldReader.arr(data, 'users');
    const out: Array<ContactUser> = [];
    for (let i: number = 0; i < raw.length; i++) {
      const prof: Record<string, Object> | null = JsonFieldReader.asRecord(raw[i]);
      if (prof !== null) {
        out.push(OpenMeetingJsonParsers.parseUserProfileAsContact(prof));
      }
    }
    return out;
  }

  public static parseDeptMembersPage(
    data: Record<string, Object>,
    deptId: string = '',
    deptName: string = ''
  ): DeptMembersPageResult {
    const restricted: boolean = JsonFieldReader.bool(data, 'restricted', false);
    const raw: Array<Object> = JsonFieldReader.arr(data, 'members');
    const out: Array<ContactUser> = [];
    for (let i: number = 0; i < raw.length; i++) {
      const item: Record<string, Object> | null = JsonFieldReader.asRecord(raw[i]);
      if (item === null) {
        continue;
      }
      const prof: Record<string, Object> | null = JsonFieldReader.obj(item, 'profile');
      const src: Record<string, Object> = prof !== null ? prof : item;
      out.push(OpenMeetingJsonParsers.parseUserProfileAsContact(src, '', false, deptId, deptName));
    }
    return {
      members: out,
      restricted: restricted,
      total: JsonFieldReader.num(data, 'total', -1),
      receivedCount: raw.length
    };
  }

  public static parseActiveCallSession(data: Record<string, Object>): CallInviteMessage | null {
    const sess: Record<string, Object> | null = JsonFieldReader.obj(data, 'session');
    if (sess === null) {
      return null;
    }
    return OpenMeetingJsonParsers.parseCallInviteMessage(sess);
  }

  public static parseHostUserIdFromRoomMetadata(rawMetadata: string): string {
    const trimmed: string = rawMetadata.trim();
    if (trimmed.length === 0) {
      return '';
    }
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
    if (root === null) {
      return '';
    }
    const detailObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'detail');
    const infoObj: Record<string, Object> | null = detailObj !== null ? JsonFieldReader.obj(detailObj, 'info') : null;
    if (infoObj === null) {
      return '';
    }
    const creatorDef: Record<string, Object> | null = JsonFieldReader.obj(infoObj, 'creatorDefinedMeeting');
    const sysGen: Record<string, Object> | null = JsonFieldReader.obj(infoObj, 'systemGenerated');
    const hostFromDef: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'hostUserID').trim() : '';
    if (hostFromDef.length > 0) {
      return hostFromDef;
    }
    return sysGen !== null ? JsonFieldReader.str(sysGen, 'creatorUserID').trim() : '';
  }

  public static parseCoHostUserIdsFromRoomMetadata(rawMetadata: string): Array<string> {
    const trimmed: string = rawMetadata.trim();
    if (trimmed.length === 0) {
      return [];
    }
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
    if (root === null) {
      return [];
    }
    const detailObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'detail');
    const infoObj: Record<string, Object> | null = detailObj !== null ? JsonFieldReader.obj(detailObj, 'info') : null;
    const creatorDef: Record<string, Object> | null = infoObj !== null ? JsonFieldReader.obj(infoObj, 'creatorDefinedMeeting') : null;
    const effectiveHost: string = OpenMeetingJsonParsers.parseHostUserIdFromRoomMetadata(trimmed);
    const out: Array<string> = [];
    const pushUnique = (rawId: string): void => {
      const id: string = rawId.trim();
      if (id.length > 0 && id !== effectiveHost && out.indexOf(id) < 0) {
        out.push(id);
      }
    };
    const collectFrom = (obj: Record<string, Object> | null): void => {
      if (obj === null) {
        return;
      }
      const keys: Array<string> = ['coHostUSerID', 'coHostUserID', 'coHostUserIDs', 'cohostUserIds', 'coHostUserIds'];
      for (let k: number = 0; k < keys.length; k++) {
        const key: string = keys[k];
        const arr: Array<Object> = JsonFieldReader.arr(obj, key);
        if (arr.length > 0) {
          for (let i: number = 0; i < arr.length; i++) {
            if (typeof arr[i] === 'string') {
              pushUnique(arr[i] as string);
            }
          }
          continue;
        }
        const single: string = JsonFieldReader.str(obj, key).trim();
        if (single.length > 0) {
          const parts: Array<string> = single.split(',');
          for (let i: number = 0; i < parts.length; i++) {
            pushUnique(parts[i]);
          }
        }
      }
    };
    collectFrom(creatorDef);
    collectFrom(infoObj);
    collectFrom(root);
    return out;
  }

  public static parseAgentToken(data: Record<string, Object>, expectedMeetingId: string): AgentTokenResult {
    if (JsonFieldReader.bool(data, 'conflict', false)) {
      return { conflict: true, credentials: null };
    }
    const lk: Record<string, Object> | null = JsonFieldReader.obj(data, 'liveKit');
    const url: string = lk !== null ? JsonFieldReader.str(lk, 'url') : '';
    const token: string = lk !== null ? JsonFieldReader.str(lk, 'token') : '';
    const respMeetingId: string = JsonFieldReader.str(data, 'meetingID', expectedMeetingId);
    if (respMeetingId !== expectedMeetingId || url.length === 0 || token.length === 0) {
      return { conflict: false, credentials: null };
    }
    return {
      conflict: false,
      credentials: {
        meetingId: expectedMeetingId,
        meetingNumber: '',
        title: '',
        livekitUrl: url,
        livekitToken: token,
        hostUserId: '',
        e2eeRequired: false
      }
    };
  }

  public static parseAgentStatus(data: Record<string, Object>, expectedMeetingId: string): AgentStatusResult {
    const meetingId: string = JsonFieldReader.str(data, 'meetingID', expectedMeetingId);
    const hasOnlineAgent: boolean = JsonFieldReader.bool(data, 'hasOnlineAgent', false);
    const rawAgents: Array<Object> = JsonFieldReader.arr(data, 'agents');
    const agents: Array<AgentExistingInfo> = [];
    for (let i: number = 0; i < rawAgents.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawAgents[i]);
      if (rec === null) {
        continue;
      }
      agents.push({
        ownerUserId: JsonFieldReader.str(rec, 'ownerUserID'),
        role: JsonFieldReader.str(rec, 'role'),
        state: JsonFieldReader.str(rec, 'state'),
        targetLanguage: JsonFieldReader.str(rec, 'targetLanguage')
      });
    }
    return {
      meetingId: meetingId,
      hasOnlineAgent: hasOnlineAgent,
      agents: agents
    };
  }
}
