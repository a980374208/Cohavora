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
  public static parseAuthSession(
    data: Record<string, Object>,
    serverBaseUrl: string,
    allowHttpCleartext: boolean,
    accountFallback: string = ''
  ): AuthSession | null {
    const accessToken: string = JsonFieldReader.str(
      data,
      'accessToken',
      JsonFieldReader.str(data, 'token', JsonFieldReader.str(data, 'imToken'))
    );
    const chatToken: string = JsonFieldReader.str(data, 'chatToken', accessToken);
    const userId: string = JsonFieldReader.str(data, 'userID', JsonFieldReader.str(data, 'userId'));
    if (accessToken.length === 0 || userId.length === 0) {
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
      faceUrl: JsonFieldReader.str(data, 'faceURL', JsonFieldReader.str(data, 'faceUrl')),
      expiresAtMs: accessExpMs,
      allowHttpCleartext: allowHttpCleartext,
      refreshToken: JsonFieldReader.str(data, 'refreshToken'),
      sessionId: JsonFieldReader.str(data, 'sessionID', JsonFieldReader.str(data, 'sessionId')),
      tokenVersion: JsonFieldReader.num(data, 'tokenVersion', 0),
      accessIssuedAtMs: serverTimeMs > 0 ? serverTimeMs : nowMs,
      accessTokenExpiresAtMs: accessExpMs,
      refreshTokenExpiresAtMs: JsonFieldReader.num(data, 'refreshTokenExpiresAtMs', 0),
      serverClockOffsetMs: serverTimeMs > 0 ? serverTimeMs - nowMs : 0,
      initialActiveSessions: initialSessions
    };
  }

  public static parseActiveSessionInfo(rec: Record<string, Object>): ActiveSessionInfo {
    const parsedOnline: boolean | null = JsonFieldReader.optBool(rec, 'online');
    return {
      sessionId: JsonFieldReader.str(rec, 'sessionID', JsonFieldReader.str(rec, 'sessionId')),
      deviceId: JsonFieldReader.str(rec, 'deviceID', JsonFieldReader.str(rec, 'deviceId')),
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
    const accessToken: string = JsonFieldReader.str(
      data,
      'accessToken',
      JsonFieldReader.str(data, 'token')
    );
    if (accessToken.length === 0) {
      return null;
    }
    return {
      accessToken: accessToken,
      refreshToken: JsonFieldReader.str(data, 'refreshToken'),
      sessionId: JsonFieldReader.str(data, 'sessionID', JsonFieldReader.str(data, 'sessionId')),
      tokenVersion: JsonFieldReader.num(data, 'tokenVersion', 0),
      accessTokenExpiresAtMs: JsonFieldReader.num(data, 'accessTokenExpiresAtMs', 0),
      refreshTokenExpiresAtMs: JsonFieldReader.num(data, 'refreshTokenExpiresAtMs', 0),
      serverTimeMs: JsonFieldReader.num(data, 'serverTimeMs', 0)
    };
  }

  public static parseUserProfile(data: Record<string, Object>): UserProfile {
    const userObj: Record<string, Object> =
      JsonFieldReader.obj(data, 'profile') ?? JsonFieldReader.obj(data, 'user') ?? data;
    const deptNames: Array<string> = JsonFieldReader.strList(userObj, 'departmentNames');
    const deptFallback: string = deptNames.length > 0 ? deptNames[0] : '';
    return {
      userId: JsonFieldReader.str(userObj, 'userID', JsonFieldReader.str(userObj, 'userId')),
      account: JsonFieldReader.str(userObj, 'account'),
      nickname: JsonFieldReader.str(userObj, 'nickname'),
      faceUrl: JsonFieldReader.str(userObj, 'faceURL', JsonFieldReader.str(userObj, 'faceUrl')),
      phoneNumber: JsonFieldReader.str(userObj, 'phone', JsonFieldReader.str(userObj, 'phoneNumber')),
      email: JsonFieldReader.str(userObj, 'email'),
      departmentName: JsonFieldReader.str(userObj, 'departmentName', deptFallback),
      position: JsonFieldReader.str(userObj, 'jobTitle', JsonFieldReader.str(userObj, 'position')),
      signature: JsonFieldReader.str(userObj, 'signature'),
      personalMeetingId: JsonFieldReader.str(userObj, 'personalMeetingID', JsonFieldReader.str(userObj, 'personalMeetingId'))
    };
  }

  public static parseLiveKitCredentials(
    data: Record<string, Object>,
    fallbackMeetingId: string = ''
  ): LiveKitJoinCredentials {
    const lk: Record<string, Object> = JsonFieldReader.obj(data, 'liveKit') ?? data;
    const detailObj: Record<string, Object> | null = JsonFieldReader.obj(data, 'detail');
    const infoObj: Record<string, Object> | null =
      detailObj !== null ? JsonFieldReader.obj(detailObj, 'info') : JsonFieldReader.obj(data, 'info');
    const sysGen: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'systemGenerated') : null;
    const creatorDef: Record<string, Object> | null =
      infoObj !== null ? JsonFieldReader.obj(infoObj, 'creatorDefinedMeeting') : null;

    let meetingId: string = JsonFieldReader.str(data, 'meetingID');
    if (meetingId.length === 0 && sysGen !== null) {
      meetingId = JsonFieldReader.str(sysGen, 'meetingID');
    }
    if (meetingId.length === 0 && infoObj !== null) {
      meetingId = JsonFieldReader.str(infoObj, 'meetingID');
    }
    if (meetingId.length === 0) {
      meetingId = fallbackMeetingId;
    }

    let meetingNumber: string = JsonFieldReader.str(data, 'meetingNumber');
    if (meetingNumber.length === 0 && infoObj !== null) {
      meetingNumber = JsonFieldReader.str(infoObj, 'meetingNumber');
    }
    if (meetingNumber.length === 0) {
      meetingNumber = meetingId;
    }

    let title: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'title') : '';
    if (title.length === 0 && infoObj !== null) {
      title = JsonFieldReader.str(infoObj, 'title');
    }
    if (title.length === 0) {
      title = JsonFieldReader.str(data, 'title');
    }

    let hostUserId: string = creatorDef !== null ? JsonFieldReader.str(creatorDef, 'hostUserID') : '';
    if (hostUserId.length === 0 && sysGen !== null) {
      hostUserId = JsonFieldReader.str(sysGen, 'creatorUserID');
    }
    if (hostUserId.length === 0 && infoObj !== null) {
      hostUserId = JsonFieldReader.str(infoObj, 'hostUserID');
    }
    if (hostUserId.length === 0) {
      hostUserId = JsonFieldReader.str(data, 'hostUserID');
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
      livekitUrl: JsonFieldReader.str(lk, 'url', JsonFieldReader.str(data, 'livekitUrl')),
      livekitToken: JsonFieldReader.str(lk, 'token', JsonFieldReader.str(data, 'livekitToken')),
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

    const rawStatus: string = (
      sysGen !== null
        ? JsonFieldReader.str(sysGen, 'status', 'scheduled')
        : JsonFieldReader.str(item, 'status', 'scheduled')
    ).toLowerCase();
    let status: MeetingRecordStatus = MeetingRecordStatus.SCHEDULED;
    if (
      rawStatus === 'in-progress' ||
      rawStatus === 'in_progress' ||
      rawStatus === 'started' ||
      rawStatus === 'ongoing'
    ) {
      status = MeetingRecordStatus.IN_PROGRESS;
    } else if (rawStatus === 'ended' || rawStatus === 'completed') {
      status = MeetingRecordStatus.ENDED;
    } else if (rawStatus === 'cancelled' || rawStatus === 'canceled') {
      status = MeetingRecordStatus.CANCELLED;
    }

    const meetingId: string = sysGen !== null
      ? JsonFieldReader.str(sysGen, 'meetingID', JsonFieldReader.str(item, 'meetingID'))
      : JsonFieldReader.str(item, 'meetingID', JsonFieldReader.str(item, 'meetingId'));
    const title: string = creatorDef !== null
      ? JsonFieldReader.str(creatorDef, 'title', 'Cohavora Meeting')
      : JsonFieldReader.str(item, 'title', 'Cohavora Meeting');
    const hostUserId: string = creatorDef !== null
      ? JsonFieldReader.str(
          creatorDef,
          'hostUserID',
          sysGen !== null ? JsonFieldReader.str(sysGen, 'creatorUserID') : ''
        )
      : JsonFieldReader.str(item, 'hostUserID', JsonFieldReader.str(item, 'creatorUserID'));
    const hostName: string = sysGen !== null
      ? JsonFieldReader.str(sysGen, 'creatorNickname', JsonFieldReader.str(item, 'hostName'))
      : JsonFieldReader.str(item, 'hostNickname', JsonFieldReader.str(item, 'hostName'));

    let startTimeMs: number = JsonFieldReader.num(item, 'scheduledStartTime', JsonFieldReader.num(item, 'startTimeMs'));
    if (startTimeMs <= 0 && creatorDef !== null) {
      const schedSec: number = JsonFieldReader.num(creatorDef, 'scheduledTime', 0);
      if (schedSec > 0) {
        startTimeMs = schedSec < 100000000000 ? schedSec * 1000 : schedSec;
      }
    }
    if (startTimeMs <= 0 && sysGen !== null) {
      const startSec: number = JsonFieldReader.num(sysGen, 'startTime', 0);
      if (startSec > 0) {
        startTimeMs = startSec < 100000000000 ? startSec * 1000 : startSec;
      }
    }

    let durationMin: number = JsonFieldReader.num(item, 'durationMinutes', 0);
    if (durationMin <= 0 && creatorDef !== null) {
      const durSec: number = JsonFieldReader.num(creatorDef, 'meetingDuration', 0);
      if (durSec > 0) {
        durationMin = Math.max(1, Math.round(durSec / 60));
      }
    }
    if (durationMin <= 0) {
      durationMin = 60;
    }

    const pwd: string = creatorDef !== null
      ? JsonFieldReader.str(creatorDef, 'password')
      : JsonFieldReader.str(item, 'password');
    const repeatObj: Record<string, Object> | null = JsonFieldReader.obj(item, 'repeatInfo');
    const repeatType: string = repeatObj !== null
      ? JsonFieldReader.str(repeatObj, 'repeatType', 'None')
      : JsonFieldReader.str(item, 'repeatType', 'None');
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
      meetingNumber: JsonFieldReader.str(item, 'meetingNumber', meetingId),
      title: title,
      hostUserId: hostUserId,
      hostName: hostName,
      startTimeMs: startTimeMs,
      durationMinutes: durationMin,
      status: status,
      hasPassword: pwd.length > 0 || JsonFieldReader.bool(item, 'hasPassword', false),
      participantIds: JsonFieldReader.strList(item, 'participantUserIDs'),
      canJoin: status === MeetingRecordStatus.SCHEDULED || status === MeetingRecordStatus.IN_PROGRESS,
      canCancel: JsonFieldReader.bool(item, 'canCancel', true),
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

    const detailItems: Array<Object> = JsonFieldReader.arr(data, 'meetingDetails');
    const rawMeetings: Array<Object> =
      detailItems.length > 0 ? detailItems : JsonFieldReader.arr(data, 'meetings');
    for (let i: number = 0; i < rawMeetings.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawMeetings[i]);
      if (rec === null) {
        continue;
      }
      const parsed: ScheduledMeetingItem = OpenMeetingJsonParsers.parseScheduledMeeting(rec);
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
        recordId: JsonFieldReader.str(rec, 'recordID', JsonFieldReader.str(rec, 'recordId')),
        meetingId: JsonFieldReader.str(rec, 'meetingID', JsonFieldReader.str(rec, 'meetingId')),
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

    const contactItems: Array<Object> = JsonFieldReader.arr(data, 'contacts');
    const rawFriends: Array<Object> =
      contactItems.length > 0 ? contactItems : JsonFieldReader.arr(data, 'friends');
    for (let i: number = 0; i < rawFriends.length; i++) {
      const f: Record<string, Object> | null = JsonFieldReader.asRecord(rawFriends[i]);
      if (f === null) {
        continue;
      }
      const prof: Record<string, Object> | null = JsonFieldReader.obj(f, 'profile');
      const src: Record<string, Object> = prof !== null ? prof : f;
      const uid: string = JsonFieldReader.str(
        f,
        'targetUserID',
        JsonFieldReader.str(src, 'userID', JsonFieldReader.str(src, 'userId'))
      );
      const deptNames: Array<string> = JsonFieldReader.strList(src, 'departmentNames');
      friends.push({
        userId: uid,
        nickname: JsonFieldReader.str(src, 'nickname'),
        remark: JsonFieldReader.str(f, 'remark'),
        faceUrl: JsonFieldReader.str(src, 'faceURL', JsonFieldReader.str(src, 'faceUrl')),
        phoneNumber: JsonFieldReader.str(src, 'phone', JsonFieldReader.str(src, 'phoneNumber')),
        email: JsonFieldReader.str(src, 'email'),
        departmentId: JsonFieldReader.str(f, 'departmentID'),
        departmentName: JsonFieldReader.str(src, 'departmentName', deptNames.length > 0 ? deptNames[0] : ''),
        position: JsonFieldReader.str(src, 'jobTitle', JsonFieldReader.str(src, 'position')),
        isFriend: true,
        signature: JsonFieldReader.str(src, 'signature'),
        personalMeetingId: JsonFieldReader.str(src, 'personalMeetingID', JsonFieldReader.str(src, 'personalMeetingId')),
        groupIds: JsonFieldReader.strList(f, 'groupIDs'),
        isBlocked: JsonFieldReader.bool(f, 'isBlocked', false)
      });
    }

    const rawRequests: Array<Object> = JsonFieldReader.arr(data, 'friendRequests');
    for (let i: number = 0; i < rawRequests.length; i++) {
      const r: Record<string, Object> | null = JsonFieldReader.asRecord(rawRequests[i]);
      if (r === null) {
        continue;
      }
      const handleCode: number = JsonFieldReader.num(r, 'handleResult', 0);
      let status: FriendRequestStatus = FriendRequestStatus.PENDING;
      if (handleCode === 1) {
        status = FriendRequestStatus.ACCEPTED;
      } else if (handleCode === -1) {
        status = FriendRequestStatus.REJECTED;
      }
      const fromProf: Record<string, Object> | null = JsonFieldReader.obj(r, 'fromProfile');
      const fromId: string = JsonFieldReader.str(r, 'fromUserID');
      const profNickname: string = fromProf !== null ? JsonFieldReader.str(fromProf, 'nickname', JsonFieldReader.str(fromProf, 'account')) : '';
      const profFaceUrl: string = fromProf !== null ? JsonFieldReader.str(fromProf, 'faceURL', JsonFieldReader.str(fromProf, 'faceUrl')) : '';
      requests.push({
        requestId: JsonFieldReader.str(r, 'requestID', fromId),
        fromUserId: fromId,
        fromNickname: JsonFieldReader.str(r, 'fromNickname', profNickname.length > 0 ? profNickname : fromId),
        fromFaceUrl: JsonFieldReader.str(r, 'fromFaceURL', profFaceUrl),
        toUserId: JsonFieldReader.str(r, 'toUserID'),
        reqMsg: JsonFieldReader.str(r, 'reqMsg', JsonFieldReader.str(r, 'greeting')),
        handleResult: status,
        createdAtMs: JsonFieldReader.num(r, 'createTime', JsonFieldReader.num(r, 'createdAtMs', 0))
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
        groupName: JsonFieldReader.str(g, 'name', JsonFieldReader.str(g, 'groupName')),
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
    if (rawDepts.length === 0) {
      const rootObj: Record<string, Object> | null = JsonFieldReader.obj(data, 'root');
      if (rootObj === null) {
        return createEmptyOrgTree();
      }
      const rootDept: OrgDepartment = OpenMeetingJsonParsers.parseDepartment(rootObj);
      return {
        rootDepartmentId: rootDept.departmentId,
        organizationName: JsonFieldReader.str(data, 'organizationName', rootDept.name),
        departments: [rootDept],
        totalMembers: JsonFieldReader.num(data, 'totalMembers', rootDept.memberCount),
        syncedAtMs: Date.now()
      };
    }

    const flatDepts: Array<OrgDepartment> = [];
    const byId: Map<string, OrgDepartment> = new Map<string, OrgDepartment>();
    let memberTotal: number = 0;
    let hasFlatParents: boolean = false;
    for (let i: number = 0; i < rawDepts.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(rawDepts[i]);
      if (rec !== null) {
        const parsed: OrgDepartment = OpenMeetingJsonParsers.parseDepartment(rec);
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
    const deptId: string = JsonFieldReader.str(
      rec,
      'deptID',
      JsonFieldReader.str(rec, 'departmentID', JsonFieldReader.str(rec, 'departmentId'))
    );
    const deptName: string = JsonFieldReader.str(rec, 'name');
    for (let i: number = 0; i < rawMembers.length; i++) {
      const m: Record<string, Object> | null = JsonFieldReader.asRecord(rawMembers[i]);
      if (m !== null) {
        const prof: Record<string, Object> | null = JsonFieldReader.obj(m, 'profile');
        const src: Record<string, Object> = prof !== null ? prof : m;
        members.push({
          userId: JsonFieldReader.str(src, 'userID', JsonFieldReader.str(src, 'userId')),
          account: JsonFieldReader.str(src, 'account'),
          nickname: JsonFieldReader.str(src, 'nickname'),
          faceUrl: JsonFieldReader.str(src, 'faceURL', JsonFieldReader.str(src, 'faceUrl')),
          departmentId: JsonFieldReader.str(m, 'deptID', JsonFieldReader.str(src, 'departmentID', deptId)),
          departmentName: JsonFieldReader.str(src, 'departmentName', deptName),
          position: JsonFieldReader.str(src, 'jobTitle', JsonFieldReader.str(src, 'position')),
          email: JsonFieldReader.str(src, 'email'),
          phoneNumber: JsonFieldReader.str(src, 'phone', JsonFieldReader.str(src, 'phoneNumber')),
          order: JsonFieldReader.num(m, 'sortOrder', JsonFieldReader.num(m, 'order', i))
        });
      }
    }

    return {
      departmentId: deptId,
      parentDepartmentId: JsonFieldReader.str(rec, 'parentID', JsonFieldReader.str(rec, 'parentDepartmentID')),
      name: deptName,
      order: JsonFieldReader.num(rec, 'sortOrder', JsonFieldReader.num(rec, 'order', 0)),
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
    } else if (rawStatus === 'in_meeting' || rawStatus === 'inmeeting') {
      status = UserPresenceStatus.IN_MEETING;
    } else if (rawStatus === 'busy' || rawStatus === 'away') {
      status = UserPresenceStatus.BUSY;
    }
    return {
      userId: JsonFieldReader.str(rec, 'userID', JsonFieldReader.str(rec, 'userId')),
      status: status,
      inMeetingId: JsonFieldReader.str(rec, 'inMeetingID', JsonFieldReader.str(rec, 'meetingID')),
      platform: JsonFieldReader.str(rec, 'platform'),
      updatedAtMs: JsonFieldReader.num(rec, 'updatedAtMs', Date.now())
    };
  }

  public static parseCallInviteMessage(rec: Record<string, Object>): CallInviteMessage | null {
    const sessObj: Record<string, Object> = JsonFieldReader.obj(rec, 'session') ?? rec;
    const callId: string = JsonFieldReader.str(
      sessObj,
      'callID',
      JsonFieldReader.str(sessObj, 'callId', JsonFieldReader.str(rec, 'callID', JsonFieldReader.str(rec, 'callId')))
    );
    if (callId.length === 0) {
      return null;
    }
    const mediaRaw: string = JsonFieldReader.str(
      sessObj,
      'mediaType',
      JsonFieldReader.str(sessObj, 'callType', JsonFieldReader.str(rec, 'mediaType', 'video'))
    ).toLowerCase();
    const lk: Record<string, Object> | null =
      JsonFieldReader.obj(rec, 'liveKit') ?? JsonFieldReader.obj(sessObj, 'liveKit');
    const lkMeetingId: string = lk !== null ? JsonFieldReader.str(lk, 'meetingID') : '';
    const roomName: string = JsonFieldReader.str(
      sessObj,
      'roomName',
      JsonFieldReader.str(
        sessObj,
        'meetingID',
        JsonFieldReader.str(rec, 'roomName', JsonFieldReader.str(rec, 'meetingID', lkMeetingId))
      )
    );
    const livekitUrl: string = lk !== null
      ? JsonFieldReader.str(lk, 'url', JsonFieldReader.str(rec, 'livekitUrl', JsonFieldReader.str(sessObj, 'livekitUrl')))
      : JsonFieldReader.str(rec, 'livekitUrl', JsonFieldReader.str(sessObj, 'livekitUrl'));
    const livekitToken: string = lk !== null
      ? JsonFieldReader.str(lk, 'token', JsonFieldReader.str(rec, 'livekitToken', JsonFieldReader.str(sessObj, 'livekitToken')))
      : JsonFieldReader.str(rec, 'livekitToken', JsonFieldReader.str(sessObj, 'livekitToken'));
    return {
      callId: callId,
      roomName: roomName,
      livekitUrl: livekitUrl,
      livekitToken: livekitToken,
      e2eeRequired: JsonFieldReader.bool(sessObj, 'e2eeRequired', false) ||
        JsonFieldReader.bool(rec, 'e2eeRequired', false) ||
        (lk !== null && JsonFieldReader.bool(lk, 'e2eeRequired', false)),
      callerUserId: JsonFieldReader.str(sessObj, 'callerUserID', JsonFieldReader.str(rec, 'callerUserID')),
      callerNickname: JsonFieldReader.str(sessObj, 'callerNickname', JsonFieldReader.str(rec, 'callerNickname')),
      callerFaceUrl: JsonFieldReader.str(sessObj, 'callerFaceURL', JsonFieldReader.str(rec, 'callerFaceURL')),
      calleeUserId: JsonFieldReader.str(sessObj, 'calleeUserID', JsonFieldReader.str(rec, 'calleeUserID')),
      calleeNickname: JsonFieldReader.str(sessObj, 'calleeNickname', JsonFieldReader.str(rec, 'calleeNickname')),
      callType: mediaRaw === 'audio' ? CallType.AUDIO : CallType.VIDEO,
      createdAtMs: JsonFieldReader.num(sessObj, 'createdAtMs', JsonFieldReader.num(rec, 'createdAtMs', Date.now())),
      timeoutSeconds: JsonFieldReader.num(
        sessObj,
        'timeoutSeconds',
        JsonFieldReader.num(
          sessObj,
          'timeoutSec',
          JsonFieldReader.num(rec, 'timeoutSeconds', JsonFieldReader.num(rec, 'timeoutSec', 35))
        )
      ),
      endReason: JsonFieldReader.str(
        rec,
        'reason',
        JsonFieldReader.str(
          sessObj,
          'reason',
          JsonFieldReader.str(sessObj, 'state', JsonFieldReader.str(rec, 'state'))
        )
      ),
      isMeetingInvite: JsonFieldReader.bool(sessObj, 'isMeetingInvite', false) ||
        JsonFieldReader.str(sessObj, 'mode', JsonFieldReader.str(rec, 'mode')).trim().toLowerCase() === 'meeting_invite',
      meetingTitle: JsonFieldReader.str(
        sessObj,
        'meetingTitle',
        JsonFieldReader.str(rec, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'))
      ),
      keyOffer: JsonFieldReader.str(sessObj, 'keyOffer', JsonFieldReader.str(rec, 'keyOffer')),
      keyRoomSid: JsonFieldReader.str(
        sessObj,
        'keyRoomSID',
        JsonFieldReader.str(
          sessObj,
          'keyRoomSid',
          JsonFieldReader.str(rec, 'keyRoomSID', JsonFieldReader.str(rec, 'keyRoomSid'))
        )
      ),
      expiresAtMs: JsonFieldReader.num(sessObj, 'expiresAtMs', JsonFieldReader.num(rec, 'expiresAtMs', 0))
    };
  }

  public static parseUserProfileAsContact(
    profile: Record<string, Object>,
    remark: string = '',
    isFriend: boolean = false,
    fallbackDeptId: string = '',
    fallbackDeptName: string = ''
  ): ContactUser {
    const uid: string = JsonFieldReader.str(profile, 'userID', JsonFieldReader.str(profile, 'userId'));
    const deptNames: Array<string> = JsonFieldReader.strList(profile, 'departmentNames');
    const deptName: string = JsonFieldReader.str(
      profile,
      'departmentName',
      deptNames.length > 0 ? deptNames[0] : fallbackDeptName
    );
    return {
      userId: uid,
      account: JsonFieldReader.str(profile, 'account'),
      nickname: JsonFieldReader.str(profile, 'nickname', JsonFieldReader.str(profile, 'account', uid)),
      remark: remark,
      faceUrl: JsonFieldReader.str(profile, 'faceURL', JsonFieldReader.str(profile, 'faceUrl')),
      phoneNumber: JsonFieldReader.str(profile, 'phone', JsonFieldReader.str(profile, 'phoneNumber')),
      email: JsonFieldReader.str(profile, 'email'),
      departmentId: JsonFieldReader.str(profile, 'deptID', JsonFieldReader.str(profile, 'departmentID', fallbackDeptId)),
      departmentName: deptName,
      position: JsonFieldReader.str(profile, 'jobTitle', JsonFieldReader.str(profile, 'position')),
      isFriend: isFriend,
      signature: JsonFieldReader.str(profile, 'signature'),
      personalMeetingId: JsonFieldReader.str(profile, 'personalMeetingID', JsonFieldReader.str(profile, 'personalMeetingId')),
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
      const statusInt: number = JsonFieldReader.num(r, 'status', JsonFieldReader.num(r, 'handleResult', 0));
      if (statusInt !== 0) {
        continue;
      }
      const fromId: string = JsonFieldReader.str(r, 'fromUserID');
      const fromProf: Record<string, Object> | null = JsonFieldReader.obj(r, 'fromProfile');
      const profName: string = fromProf !== null
        ? JsonFieldReader.str(fromProf, 'nickname', JsonFieldReader.str(fromProf, 'account'))
        : '';
      const profFace: string = fromProf !== null
        ? JsonFieldReader.str(fromProf, 'faceURL', JsonFieldReader.str(fromProf, 'faceUrl'))
        : '';
      out.push({
        requestId: reqId,
        fromUserId: fromId,
        fromNickname: JsonFieldReader.str(r, 'fromNickname', profName.length > 0 ? profName : fromId),
        fromFaceUrl: JsonFieldReader.str(r, 'fromFaceURL', profFace),
        toUserId: JsonFieldReader.str(r, 'toUserID'),
        reqMsg: JsonFieldReader.str(r, 'greeting', JsonFieldReader.str(r, 'reqMsg')),
        handleResult: FriendRequestStatus.PENDING,
        createdAtMs: JsonFieldReader.num(r, 'createdAtMs', JsonFieldReader.num(r, 'createTime', 0))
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
    const hostFromInfo: string = JsonFieldReader.str(infoObj, 'hostUserID').trim();
    if (hostFromInfo.length > 0) {
      return hostFromInfo;
    }
    const creatorFromSysGen: string = sysGen !== null ? JsonFieldReader.str(sysGen, 'creatorUserID').trim() : '';
    if (creatorFromSysGen.length > 0) {
      return creatorFromSysGen;
    }
    return JsonFieldReader.str(infoObj, 'creatorUserID').trim();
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
