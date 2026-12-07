// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum MeetingRecordStatus {
  SCHEDULED = 'scheduled',
  IN_PROGRESS = 'in_progress',
  ENDED = 'ended',
  CANCELLED = 'cancelled'
}

export interface ScheduledMeetingItem {
  meetingId: string;
  meetingNumber: string;
  title: string;
  hostUserId: string;
  hostName: string;
  startTimeMs: number;
  durationMinutes: number;
  status: MeetingRecordStatus;
  hasPassword: boolean;
  participantIds: Array<string>;
  canJoin: boolean;
  canCancel: boolean;
  isInstant: boolean;
  repeatType?: string;
  password?: string;
  e2eeRequired?: boolean;
  inviteeIds?: Array<string>;
}

export interface MeetingRecordItem {
  recordId: string;
  meetingId: string;
  title: string;
  startTimeMs: number;
  endTimeMs: number;
  participantCount: number;
  summaryText: string;
  transcriptPath: string;
  recordingPath: string;
}

export interface MeetingScheduleCatalog {
  upcomingMeetings: Array<ScheduledMeetingItem>;
  recentMeetings: Array<ScheduledMeetingItem>;
  meetingRecords: Array<MeetingRecordItem>;
  syncedAtMs: number;
}

export function createEmptyMeetingCatalog(): MeetingScheduleCatalog {
  return {
    upcomingMeetings: [],
    recentMeetings: [],
    meetingRecords: [],
    syncedAtMs: 0
  };
}
