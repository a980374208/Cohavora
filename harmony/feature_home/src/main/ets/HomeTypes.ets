// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  ActiveSessionInfo,
  CopilotMessageUi,
  MeetingRecordItem,
  MeetingRecordStatus,
  SavedMeetingMinutesItem,
  ScheduledMeetingItem
} from 'core_model';

export interface ScheduleDraft {
  title: string;
  delayMin: string;
  durationMin: string;
  password: string;
  repeatType: string;
  inviteeUserIds: Array<string>;
}

export interface ScheduledMeetingChanges {
  title?: string;
  startTimeMs?: number;
  durationMin?: number;
  password?: string;
  repeatType?: string;
  inviteeUserIds?: Array<string>;
}

// Compare the displayed fields before converting a relative delay back to wall time.
export function scheduleChanges(before: ScheduleDraft, after: ScheduleDraft,
  nowMs: number): ScheduledMeetingChanges | null {
  const changes: ScheduledMeetingChanges = {};
  if (after.title.trim() !== before.title.trim()) {
    changes.title = after.title.trim();
  }
  if (after.delayMin !== before.delayMin) {
    const delay: number = Number.parseInt(after.delayMin, 10);
    if (Number.isFinite(delay) && delay > 0) {
      changes.startTimeMs = nowMs + delay * 60000;
    }
  }
  if (after.durationMin !== before.durationMin) {
    const duration: number = Number.parseInt(after.durationMin, 10);
    if (Number.isFinite(duration)) {
      changes.durationMin = Math.min(240, Math.max(15, duration));
    }
  }
  if (after.password !== before.password) {
    changes.password = after.password;
  }
  if (after.repeatType !== before.repeatType) {
    changes.repeatType = after.repeatType;
  }
  if (after.inviteeUserIds.length !== before.inviteeUserIds.length ||
    after.inviteeUserIds.some((id: string, i: number) => id !== before.inviteeUserIds[i])) {
    changes.inviteeUserIds = after.inviteeUserIds.slice();
  }
  return changes.title === undefined && changes.startTimeMs === undefined &&
    changes.durationMin === undefined && changes.password === undefined &&
    changes.repeatType === undefined && changes.inviteeUserIds === undefined ? null : changes;
}

export interface HomeCallbacks {
  onQuickMeeting: () => void;
  onJoinMeeting: (
    code: string,
    password: string,
    micOn: boolean,
    camOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ) => void;
  onJoinDirectLiveKit?: (
    livekitUrl: string,
    livekitToken: string,
    roomLabel: string,
    micOn: boolean,
    camOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ) => void;
  onScheduleMeeting: (
    title: string,
    startTimeMs: number,
    durationMin: number,
    password: string,
    e2eeEnabled: boolean,
    repeatType?: string,
    inviteeUserIds?: Array<string>
  ) => void;
  onUpdateScheduledMeeting?: (meetingId: string, changes: ScheduledMeetingChanges) => void;
  onFetchMeetingDetail?: (meetingId: string) => Promise<ScheduledMeetingItem | null>;
  onUpdateProfile?: (
    nickname: string,
    email: string,
    phone: string,
    signature: string
  ) => Promise<boolean>;
  onCancelMeeting: (meetingId: string) => void;
  onEnterScheduledMeeting: (item: ScheduledMeetingItem, password?: string) => void;
  onMatchesActiveMeeting?: (item: ScheduledMeetingItem) => boolean;
  onRefreshCatalog: () => void;
  onOpenWirelessShare: () => void;
  onOpenAiMinutes: () => void;
  onReturnActiveMeeting: () => void;
  onAskCopilot?: (prompt: string) => void;
  onCancelCopilot?: () => void;
  onConfirmCopilotAction?: (actionId: string) => void;
  onRejectCopilotAction?: (actionId: string) => void;
  onClearCopilot?: () => void;
  onExportMinutesMarkdown?: (item: SavedMeetingMinutesItem) => void;
  onDeleteSavedMinutes?: (id: string) => void;
  onRefreshActiveSessions?: () => void;
  onRevokeRemoteSession?: (sessionId: string) => void;
}

export enum HomeActiveSheet {
  NONE = 'none',
  JOIN = 'join',
  SCHEDULE = 'schedule',
  DETAIL = 'detail',
  RECORD = 'record',
  SCHEDULE_PASSWORD = 'schedule_password',
  EDIT_PROFILE = 'edit_profile',
  AI_COPILOT = 'ai_copilot',
  MINUTES_HISTORY = 'minutes_history',
  ACTIVE_SESSIONS = 'active_sessions'
}

export function createDefaultHomeCallbacks(): HomeCallbacks {
  return {
    onQuickMeeting: (): void => {},
    onJoinMeeting: (
      _code: string,
      _password: string,
      _micOn: boolean,
      _camOn: boolean,
      _e2eeEnabled: boolean,
      _e2eeKey: string
    ): void => {},
    onScheduleMeeting: (
      _title: string,
      _startTimeMs: number,
      _durationMin: number,
      _password: string,
      _e2eeEnabled: boolean
    ): void => {},
    onCancelMeeting: (_meetingId: string): void => {},
    onEnterScheduledMeeting: (_item: ScheduledMeetingItem, _password?: string): void => {},
    onMatchesActiveMeeting: (_item: ScheduledMeetingItem): boolean => false,
    onRefreshCatalog: (): void => {},
    onOpenWirelessShare: (): void => {},
    onOpenAiMinutes: (): void => {},
    onReturnActiveMeeting: (): void => {}
  };
}

export function createPlaceholderScheduledItem(): ScheduledMeetingItem {
  return {
    meetingId: '',
    meetingNumber: '',
    title: '',
    hostUserId: '',
    hostName: '',
    startTimeMs: 0,
    durationMinutes: 45,
    status: MeetingRecordStatus.SCHEDULED,
    hasPassword: false,
    participantIds: [],
    canJoin: false,
    canCancel: false,
    isInstant: false
  };
}

export function createPlaceholderHistoryRecord(): MeetingRecordItem {
  return {
    recordId: '',
    meetingId: '',
    title: '',
    startTimeMs: 0,
    endTimeMs: 0,
    participantCount: 0,
    summaryText: '',
    transcriptPath: '',
    recordingPath: ''
  };
}

export function scheduleItemKey(item: ScheduledMeetingItem): string {
  return item.meetingId.length > 0 ? item.meetingId : item.meetingNumber;
}

function sameIds(a?: Array<string>, b?: Array<string>): boolean {
  if (a === b) return true;
  if (a === undefined || b === undefined || a.length !== b.length) return false;
  for (let i: number = 0; i < a.length; i++) {
    if (a[i] !== b[i]) return false;
  }
  return true;
}

export function scheduleItemSameContent(a: ScheduledMeetingItem, b: ScheduledMeetingItem): boolean {
  return (
    a.meetingId === b.meetingId &&
    a.meetingNumber === b.meetingNumber &&
    a.title === b.title &&
    a.hostName === b.hostName &&
    a.startTimeMs === b.startTimeMs &&
    a.durationMinutes === b.durationMinutes &&
    a.status === b.status &&
    a.hasPassword === b.hasPassword &&
    a.canJoin === b.canJoin &&
    a.canCancel === b.canCancel &&
    a.hostUserId === b.hostUserId &&
    a.isInstant === b.isInstant &&
    a.repeatType === b.repeatType &&
    a.password === b.password &&
    a.e2eeConfirmed === b.e2eeConfirmed &&
    a.e2eeEnabled === b.e2eeEnabled &&
    a.e2eeRequired === b.e2eeRequired &&
    sameIds(a.participantIds, b.participantIds) &&
    sameIds(a.inviteeIds, b.inviteeIds)
  );
}

export function historyRecordKey(item: MeetingRecordItem): string {
  return item.recordId.length > 0 ? item.recordId : item.meetingId;
}

export function activeSessionKey(item: ActiveSessionInfo): string {
  return item.sessionId;
}

export function activeSessionSameContent(a: ActiveSessionInfo, b: ActiveSessionInfo): boolean {
  return (
    a.sessionId === b.sessionId &&
    a.deviceId === b.deviceId &&
    a.deviceName === b.deviceName &&
    a.appVersion === b.appVersion &&
    a.platform === b.platform &&
    a.platformGroup === b.platformGroup &&
    a.lastActiveAtMs === b.lastActiveAtMs &&
    a.isCurrent === b.isCurrent &&
    a.online === b.online
  );
}

export function historyRecordSameContent(a: MeetingRecordItem, b: MeetingRecordItem): boolean {
  return (
    a.recordId === b.recordId &&
    a.meetingId === b.meetingId &&
    a.title === b.title &&
    a.startTimeMs === b.startTimeMs &&
    a.endTimeMs === b.endTimeMs &&
    a.participantCount === b.participantCount &&
    a.summaryText === b.summaryText &&
    a.transcriptPath === b.transcriptPath &&
    a.recordingPath === b.recordingPath
  );
}

export function normalizeMeetingCodeInput(raw: string): string {
  return raw.replace(/[^A-Za-z0-9_-]/g, '').trim();
}

export function isValidE2eeAsciiKey(key: string): boolean {
  if (key.length === 0 || key.length > 4096) {
    return false;
  }
  for (let i: number = 0; i < key.length; i++) {
    const code: number = key.charCodeAt(i);
    if (code < 0x20 || code > 0x7e) {
      return false;
    }
  }
  return true;
}

export class HomeCountSyncListener implements DataChangeListener {
  private readonly onChanged: () => void;

  constructor(onChanged: () => void) {
    this.onChanged = onChanged;
  }

  onDataReloaded(): void {
    this.onChanged();
  }

  onDataAdded(_index: number): void {
    this.onChanged();
  }

  onDataAdd(_index: number): void {
    this.onChanged();
  }

  onDataMoved(_from: number, _to: number): void {
    this.onChanged();
  }

  onDataMove(_from: number, _to: number): void {
    this.onChanged();
  }

  onDataDeleted(_index: number): void {
    this.onChanged();
  }

  onDataDelete(_index: number): void {
    this.onChanged();
  }

  onDataChanged(_index: number): void {
    this.onChanged();
  }

  onDataChange(_index: number): void {
    this.onChanged();
  }

  onDatasetChange(_dataOperations: DataOperation[]): void {
    this.onChanged();
  }
}
