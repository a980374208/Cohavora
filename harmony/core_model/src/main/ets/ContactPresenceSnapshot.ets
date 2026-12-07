// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum UserPresenceStatus {
  UNKNOWN = 'unknown',
  OFFLINE = 'offline',
  ONLINE = 'online',
  IN_MEETING = 'in_meeting',
  BUSY = 'busy'
}

export interface ContactPresenceEntry {
  userId: string;
  status: UserPresenceStatus;
  inMeetingId: string;
  platform: string;
  updatedAtMs: number;
}

export class ContactPresenceSnapshot {
  public readonly entries: Map<string, ContactPresenceEntry>;
  public readonly syncedAtMs: number;

  constructor(entries: Map<string, ContactPresenceEntry> = new Map<string, ContactPresenceEntry>(), syncedAtMs: number = 0) {
    this.entries = entries;
    this.syncedAtMs = syncedAtMs;
  }

  public statusFor(userId: string): UserPresenceStatus {
    const item: ContactPresenceEntry | undefined = this.entries.get(userId);
    return item !== undefined ? item.status : UserPresenceStatus.UNKNOWN;
  }
}
