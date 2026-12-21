// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { ContactUser, GroupInfo, contactDisplayName } from '../ContactModels';
import { CohavoraLazyDataSource } from './CohavoraLazyDataSource';

export enum GroupedContactRowKind {
  GROUP_HEADER = 'group_header',
  CONTACT = 'contact'
}

export interface GroupedContactRow {
  rowKey: string;
  kind: GroupedContactRowKind;
  groupId: string;
  groupName: string;
  expanded: boolean;
  memberCount: number;
  contact: ContactUser | null;
}

export function groupedContactRowKey(row: GroupedContactRow): string {
  return row.rowKey;
}

export function groupedContactRowSameContent(a: GroupedContactRow, b: GroupedContactRow): boolean {
  if (
    a.rowKey !== b.rowKey ||
    a.kind !== b.kind ||
    a.groupId !== b.groupId ||
    a.groupName !== b.groupName ||
    a.expanded !== b.expanded ||
    a.memberCount !== b.memberCount
  ) {
    return false;
  }
  const ac: ContactUser | null = a.contact;
  const bc: ContactUser | null = b.contact;
  if (ac === null && bc === null) {
    return true;
  }
  if (ac === null || bc === null) {
    return false;
  }
  return (
    ac.userId === bc.userId &&
    ac.nickname === bc.nickname &&
    ac.remark === bc.remark &&
    ac.faceUrl === bc.faceUrl &&
    ac.position === bc.position &&
    ac.departmentName === bc.departmentName
  );
}

/**
 * MVD grouped contacts model flattening collapsible contact groups + members into
 * a virtualized CohavoraLazyDataSource with incremental diffs.
 */
export class ContactGroupedLazyModel {
  public readonly dataSource: CohavoraLazyDataSource<GroupedContactRow> =
    new CohavoraLazyDataSource<GroupedContactRow>();

  private groups: Array<GroupInfo> = [];
  private friends: Array<ContactUser> = [];
  private query: string = '';
  private ungroupedLabel: string = 'Ungrouped';
  private expandedGroups: Set<string> = new Set<string>();
  private initializedDefaults: boolean = false;

  public setData(
    groups: Array<GroupInfo>,
    friends: Array<ContactUser>,
    searchQuery: string = this.query,
    ungroupedLabel?: string
  ): void {
    this.groups = groups.slice();
    this.friends = friends.slice();
    this.query = searchQuery.trim().toLowerCase();
    if (ungroupedLabel !== undefined && ungroupedLabel.trim().length > 0) {
      this.ungroupedLabel = ungroupedLabel.trim();
    }
    if (!this.initializedDefaults && groups.length > 0) {
      this.initializedDefaults = true;
      this.expandedGroups.add(groups[0].groupId);
      this.expandedGroups.add('__ungrouped__');
    }
    this.rebuild();
  }

  public setSearchQuery(query: string): void {
    const clean: string = query.trim().toLowerCase();
    if (clean === this.query) {
      return;
    }
    this.query = clean;
    this.rebuild();
  }

  public toggleGroup(groupId: string): void {
    if (this.expandedGroups.has(groupId)) {
      this.expandedGroups.delete(groupId);
    } else {
      this.expandedGroups.add(groupId);
    }
    this.rebuild();
  }

  private matchesQuery(user: ContactUser): boolean {
    if (this.query.length === 0) {
      return true;
    }
    const hay: string =
      `${contactDisplayName(user)} ${user.account ?? ''} ${user.email} ${user.departmentName} ${user.position}`.toLowerCase();
    return hay.includes(this.query);
  }

  private rebuild(): void {
    const rows: Array<GroupedContactRow> = [];
    const knownGroupIds: Set<string> = new Set<string>();
    for (let i: number = 0; i < this.groups.length; i++) {
      knownGroupIds.add(this.groups[i].groupId);
    }
    for (let i: number = 0; i < this.groups.length; i++) {
      const grp: GroupInfo = this.groups[i];
      const members: Array<ContactUser> = [];
      for (let j: number = 0; j < this.friends.length; j++) {
        const friend: ContactUser = this.friends[j];
        const gIds: Array<string> = friend.groupIds ?? [];
        if (gIds.indexOf(grp.groupId) >= 0 && this.matchesQuery(friend)) {
          members.push(friend);
        }
      }
      if (this.query.length > 0 && members.length === 0) {
        continue;
      }
      const isExpanded: boolean = this.query.length > 0 || this.expandedGroups.has(grp.groupId);
      rows.push({
        rowKey: `grp_hdr:${grp.groupId}`,
        kind: GroupedContactRowKind.GROUP_HEADER,
        groupId: grp.groupId,
        groupName: grp.groupName,
        expanded: isExpanded,
        memberCount: members.length > 0 ? members.length : grp.memberCount,
        contact: null
      });
      if (isExpanded) {
        for (let k: number = 0; k < members.length; k++) {
          const m: ContactUser = members[k];
          rows.push({
            rowKey: `grp_mem:${grp.groupId}:${m.userId}`,
            kind: GroupedContactRowKind.CONTACT,
            groupId: grp.groupId,
            groupName: grp.groupName,
            expanded: true,
            memberCount: 0,
            contact: m
          });
        }
      }
    }
    if (this.groups.length > 0) {
      const ungroupedMembers: Array<ContactUser> = [];
      for (let j: number = 0; j < this.friends.length; j++) {
        const friend: ContactUser = this.friends[j];
        const gIds: Array<string> = friend.groupIds ?? [];
        let inKnownGroup: boolean = false;
        for (let gIdx: number = 0; gIdx < gIds.length; gIdx++) {
          if (knownGroupIds.has(gIds[gIdx])) {
            inKnownGroup = true;
            break;
          }
        }
        if (!inKnownGroup && this.matchesQuery(friend)) {
          ungroupedMembers.push(friend);
        }
      }
      if (ungroupedMembers.length > 0) {
        const ugKey: string = '__ungrouped__';
        const ugExpanded: boolean = this.query.length > 0 || this.expandedGroups.has(ugKey);
        rows.push({
          rowKey: `grp_hdr:${ugKey}`,
          kind: GroupedContactRowKind.GROUP_HEADER,
          groupId: ugKey,
          groupName: this.ungroupedLabel,
          expanded: ugExpanded,
          memberCount: ungroupedMembers.length,
          contact: null
        });
        if (ugExpanded) {
          for (let k: number = 0; k < ungroupedMembers.length; k++) {
            const m: ContactUser = ungroupedMembers[k];
            rows.push({
              rowKey: `grp_mem:${ugKey}:${m.userId}`,
              kind: GroupedContactRowKind.CONTACT,
              groupId: ugKey,
              groupName: this.ungroupedLabel,
              expanded: true,
              memberCount: 0,
              contact: m
            });
          }
        }
      }
    }
    this.dataSource.updateItems(rows, groupedContactRowKey, groupedContactRowSameContent);
  }
}
