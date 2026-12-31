// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import { BusinessNativeBridge, CohavoraLogger } from 'core_kernel';
import { DmThread, GuildChannel, GuildSnapshot } from 'core_model';

// The guild and DM requests settle independently. Keep one latest local change per
// directory key until both responses can be applied, including deletes of uncached rows.
function applyDirectoryChanges<T>(rows: Array<T>, changes: Map<string, T | null>,
  key: (row: T) => string): Array<T> {
  if (changes.size === 0) return rows;
  const merged: Map<string, T> = new Map<string, T>();
  for (let i: number = 0; i < rows.length; i++) {
    merged.set(key(rows[i]), rows[i]);
  }
  changes.forEach((value: T | null, id: string): void => {
    if (value === null) merged.delete(id);
    else merged.set(id, value);
  });
  const result: Array<T> = [];
  merged.forEach((value: T): void => { result.push(value); });
  return result;
}

interface ChannelPreferenceChange {
  muteUntilMs?: number;
  followed?: boolean;
  collapsed?: boolean;
  readSeq?: number;
}

interface ChannelLivePreview {
  seq: number;
  text: string;
  createdAtMs: number;
}

interface ChannelDirectoryUpdate extends ChannelPreferenceChange {
  latest?: ChannelLivePreview;
  unread: Set<number>;
}

export class ChannelDirectoryChanges {
  private readonly guilds: Map<string, GuildSnapshot | null> = new Map<string, GuildSnapshot | null>();
  private readonly channels: Map<string, Map<string, GuildChannel | null>> =
    new Map<string, Map<string, GuildChannel | null>>();
  private readonly updates: Map<string, Map<string, ChannelDirectoryUpdate>> =
    new Map<string, Map<string, ChannelDirectoryUpdate>>();
  private readonly threads: Map<string, DmThread | null> = new Map<string, DmThread | null>();

  public noteGuild(id: string, guild: GuildSnapshot | null): void {
    this.guilds.set(id, guild);
    this.channels.delete(id);
    if (guild === null) this.updates.delete(id);
  }

  public noteChannel(guildId: string, channelId: string, channel: GuildChannel | null): void {
    let changes: Map<string, GuildChannel | null> | undefined = this.channels.get(guildId);
    if (changes === undefined) {
      changes = new Map<string, GuildChannel | null>();
      this.channels.set(guildId, changes);
    }
    changes.set(channelId, channel);
    if (channel === null) this.updates.get(guildId)?.delete(channelId);
  }

  private updateFor(guildId: string, channelId: string): ChannelDirectoryUpdate {
    let changes: Map<string, ChannelDirectoryUpdate> | undefined = this.updates.get(guildId);
    if (changes === undefined) {
      changes = new Map<string, ChannelDirectoryUpdate>();
      this.updates.set(guildId, changes);
    }
    let update: ChannelDirectoryUpdate | undefined = changes.get(channelId);
    if (update === undefined) {
      update = { unread: new Set<number>() };
      changes.set(channelId, update);
    }
    return update;
  }

  public notePreferences(guildId: string, channelId: string, patch: ChannelPreferenceChange): void {
    const update: ChannelDirectoryUpdate = this.updateFor(guildId, channelId);
    if (patch.muteUntilMs !== undefined) update.muteUntilMs = patch.muteUntilMs;
    if (patch.followed !== undefined) update.followed = patch.followed;
    if (patch.collapsed !== undefined) update.collapsed = patch.collapsed;
    if (patch.readSeq !== undefined) update.readSeq = Math.max(update.readSeq ?? 0, patch.readSeq);
  }

  public noteMessage(guildId: string, channelId: string, latest: ChannelLivePreview, unread: boolean): void {
    const update: ChannelDirectoryUpdate = this.updateFor(guildId, channelId);
    if (update.latest === undefined || latest.seq >= update.latest.seq) update.latest = latest;
    if (unread) update.unread.add(latest.seq);
  }

  public noteThread(thread: DmThread): void {
    this.threads.set(thread.threadId, thread);
  }

  public hasThread(threadId: string): boolean {
    return this.threads.has(threadId);
  }

  public mergeThreads(rows: Array<DmThread>): Array<DmThread> {
    return applyDirectoryChanges(rows, this.threads, (row: DmThread): string => row.threadId);
  }

  public mergeGuilds(rows: Array<GuildSnapshot>): Array<GuildSnapshot> {
    const merged: Array<GuildSnapshot> =
      applyDirectoryChanges(rows, this.guilds, (row: GuildSnapshot): string => row.guildId);
    for (let i: number = 0; i < merged.length; i++) {
      const guild: GuildSnapshot = merged[i];
      const changes: Map<string, GuildChannel | null> | undefined = this.channels.get(guild.guildId);
      const updates: Map<string, ChannelDirectoryUpdate> | undefined = this.updates.get(guild.guildId);
      if (changes === undefined && updates === undefined) continue;
      // Structure events are shared by the guild. Their default personal fields cannot
      // replace the account-scoped directory, even if this channel was not cached yet.
      for (let j: number = 0; j < guild.channels.length; j++) {
        const row: GuildChannel = guild.channels[j];
        const updated: GuildChannel | null | undefined = changes?.get(row.channelId);
        const patch: ChannelDirectoryUpdate | undefined = updates?.get(row.channelId);
        if (updated === null || (updated === undefined && patch === undefined)) continue;
        const target: GuildChannel = updated ?? row;
        target.muteUntilMs = patch?.muteUntilMs ?? row.muteUntilMs;
        target.followed = patch?.followed ?? row.followed;
        target.collapsed = patch?.collapsed ?? row.collapsed;
        // Capture both boundaries before writing: without a rename the target is the directory row.
        const coveredSeq: number = row.lastMsgSeq;
        const readSeq: number = Math.max(row.lastReadSeq, patch?.readSeq ?? 0);
        let unread: number = row.unreadCount;
        if (readSeq > row.lastReadSeq) {
          unread = Math.min(unread, Math.max(0, coveredSeq - readSeq));
        }
        patch?.unread.forEach((seq: number): void => {
          if (seq > coveredSeq && seq > readSeq) unread++;
        });
        target.lastReadSeq = readSeq;
        target.unreadCount = unread;
        const latest: ChannelLivePreview | undefined = patch?.latest;
        if (latest !== undefined && latest.seq >= Math.max(coveredSeq, target.lastMsgSeq)) {
          // Edits keep the original sequence number but carry newer text.
          target.lastMsgSeq = latest.seq;
          target.lastMsgAtMs = latest.createdAtMs;
          target.lastMsgPreview = latest.text;
        } else if (coveredSeq >= target.lastMsgSeq) {
          target.lastMsgSeq = coveredSeq;
          target.lastMsgAtMs = row.lastMsgAtMs;
          target.lastMsgPreview = row.lastMsgPreview;
        }
      }
      if (changes !== undefined) {
        guild.channels = applyDirectoryChanges(guild.channels, changes, (row: GuildChannel): string => row.channelId);
      }
      guild.unreadCount = 0;
      for (let j: number = 0; j < guild.channels.length; j++) {
        guild.unreadCount += Math.max(0, guild.channels[j].unreadCount);
      }
    }
    return merged;
  }
}

export interface MessageHistoryEntry {
  id: string;
  seq: number;
  deleted: boolean;
}

interface MessageHistoryInput {
  current: Array<MessageHistoryEntry>;
  page: Array<MessageHistoryEntry>;
  changed: Array<string>;
  hasMore: boolean;
}

export interface MessageHistoryRequest {
  key: string;
  changed: Set<string>;
}

// Each conversation has one owner for its latest page, including reconnect refreshes.
export class ChannelMessageHistory<T> {
  private readonly pending: Map<string, MessageHistoryRequest> = new Map<string, MessageHistoryRequest>();
  private readonly describe: (message: T) => MessageHistoryEntry;

  constructor(describe: (message: T) => MessageHistoryEntry) {
    this.describe = describe;
  }

  public begin(key: string): MessageHistoryRequest {
    const request: MessageHistoryRequest = { key: key, changed: new Set<string>() };
    this.pending.set(key, request);
    return request;
  }

  public hasPending(key: string): boolean {
    return this.pending.has(key);
  }

  public owns(request: MessageHistoryRequest): boolean {
    return this.pending.get(request.key) === request;
  }

  public finish(request: MessageHistoryRequest): void {
    if (this.owns(request)) this.pending.delete(request.key);
  }

  public forget(key: string): void {
    this.pending.delete(key);
  }

  public clear(): void {
    this.pending.clear();
  }

  public noteChange(key: string, id: string): void {
    this.pending.get(key)?.changed.add(id);
  }

  public merge(request: MessageHistoryRequest, current: Array<T>, page: Array<T>, hasMore: boolean): Array<T> | null {
    if (!this.owns(request)) return null;
    const changes: Array<string> = [];
    request.changed.forEach((id: string): void => { changes.push(id); });
    const input: MessageHistoryInput = {
      current: current.map(this.describe),
      page: page.map(this.describe),
      changed: changes,
      hasMore: hasMore
    };

    // Only IDs, sequence numbers and deletion flags cross the native boundary.
    const raw: string = BusinessNativeBridge.guildPlanMessageHistoryJson(JSON.stringify(input));
    if (raw.length === 0) return null;
    let plan: Array<number>;
    try {
      plan = JSON.parse(raw) as Array<number>;
    } catch (err) {
      CohavoraLogger.warn('ChannelMessageHistory', 'invalidPlanJson', CohavoraLogger.formatSafeError(err as Object));
      return null;
    }
    const total: number = current.length + page.length;
    if (!Array.isArray(plan) || plan.length > total) return null;
    const selected: Array<T> = [];
    const seen: Set<number> = new Set<number>();
    for (let i: number = 0; i < plan.length; i++) {
      const index: number = plan[i];
      if (!Number.isInteger(index) || index < 0 || index >= total || seen.has(index)) return null;
      seen.add(index);
      selected.push(index < current.length ? current[index] : page[index - current.length]);
    }
    return selected;
  }
}
