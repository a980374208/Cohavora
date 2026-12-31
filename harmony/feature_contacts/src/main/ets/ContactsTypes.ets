// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CallType,
  ContactDirectorySnapshot,
  ContactPresenceEntry,
  ContactPresenceSnapshot,
  ContactUser,
  FriendRequestItem,
  FriendRequestStatus,
  GroupInfo,
  OrgMember,
  UserPresenceStatus,
  VisibleOrgNode,
  VisibleOrgNodeKind
} from 'core_model';

export interface ContactsCallbacks {
  onSearchChange: (query: string) => void;
  onRefresh: () => void;
  onSendFriendRequest: (targetAccountOrId: string, remark: string) => Promise<boolean>;
  onRespondFriendRequest: (requestId: string, accept: boolean) => void;
  onToggleStarred: (userId: string, starred: boolean) => void;
  onUpdateRemark: (userId: string, remark: string) => void;
  onToggleOrgFolder: (deptId: string) => void;
  onStartCall: (targetUserId: string, targetName: string, callType: CallType) => void;
  onInviteToMeeting: (targetUserId: string) => void;
  onRemoveContact?: (userId: string) => void;
  onManageGroup?: (action: string, groupId: string, name: string) => Promise<void>;
  onUpdateContactGroups?: (userId: string, groupIds: Array<string>) => void;
  onLoadDeptMembers?: (deptId: string, loadMore: boolean) => void;
  onRemoteDirectorySearch?: (query: string) => Promise<Array<ContactUser>>;
  onVisibleContactsChanged?: (visibleUserIds: Array<string>) => void;
}

export enum ContactsTab {
  CONTACTS = 'contacts',
  ORG_TREE = 'org_tree'
}

export enum ContactsActiveSheet {
  NONE = 'none',
  DETAIL = 'detail',
  ADD_CONTACT = 'add_contact',
  MANAGE_GROUPS = 'manage_groups'
}

export function createDefaultContactsCallbacks(): ContactsCallbacks {
  return {
    onSearchChange: (_query: string): void => {},
    onRefresh: (): void => {},
    onSendFriendRequest: async (_targetAccountOrId: string, _remark: string): Promise<boolean> => false,
    onRespondFriendRequest: (_requestId: string, _accept: boolean): void => {},
    onToggleStarred: (_userId: string, _starred: boolean): void => {},
    onUpdateRemark: (_userId: string, _remark: string): void => {},
    onToggleOrgFolder: (_deptId: string): void => {},
    onStartCall: (_targetUserId: string, _targetName: string, _callType: CallType): void => {},
    onInviteToMeeting: (_targetUserId: string): void => {}
  };
}

export function createEmptyContactDirectory(): ContactDirectorySnapshot {
  return {
    friends: [],
    friendRequests: [],
    groups: [],
    syncedAtMs: 0
  };
}

export function createPlaceholderContact(): ContactUser {
  return {
    userId: '',
    nickname: '',
    remark: '',
    faceUrl: '',
    phoneNumber: '',
    email: '',
    departmentId: '',
    departmentName: '',
    position: '',
    isFriend: false
  };
}

export function createPlaceholderFriendRequest(): FriendRequestItem {
  return {
    requestId: '',
    fromUserId: '',
    fromNickname: '',
    fromFaceUrl: '',
    toUserId: '',
    reqMsg: '',
    handleResult: FriendRequestStatus.PENDING,
    createdAtMs: 0
  };
}

export function createPlaceholderGroupInfo(): GroupInfo {
  return {
    groupId: '',
    groupName: '',
    faceUrl: '',
    ownerUserId: '',
    memberCount: 0,
    introduction: '',
    notification: ''
  };
}

export function createPlaceholderOrgNode(): VisibleOrgNode {
  return {
    nodeKey: '',
    kind: VisibleOrgNodeKind.DEPARTMENT,
    depth: 0,
    expanded: false,
    hasChildren: false,
    departmentId: '',
    departmentName: '',
    memberCount: 0,
    member: null
  };
}

export function orgMemberToContactUser(member: OrgMember, existingFriends: Array<ContactUser>): ContactUser {
  for (let i: number = 0; i < existingFriends.length; i++) {
    if (existingFriends[i].userId === member.userId) {
      return existingFriends[i];
    }
  }
  return {
    userId: member.userId,
    account: member.account,
    nickname: member.nickname,
    remark: '',
    faceUrl: member.faceUrl,
    phoneNumber: member.phoneNumber,
    email: member.email,
    departmentId: member.departmentId,
    departmentName: member.departmentName,
    position: member.position,
    isFriend: false
  };
}

export function resolvePresenceStatus(
  snapshot: ContactPresenceSnapshot,
  userId: string
): UserPresenceStatus {
  if (userId.length === 0) {
    return UserPresenceStatus.UNKNOWN;
  }
  const entry: ContactPresenceEntry | undefined = snapshot.entries.get(userId);
  if (entry !== undefined) {
    return entry.status;
  }
  return UserPresenceStatus.UNKNOWN;
}

export function contactUserKey(user: ContactUser): string {
  return user.userId;
}

export function contactUserSameContent(a: ContactUser, b: ContactUser): boolean {
  return (
    a.userId === b.userId &&
    a.account === b.account &&
    a.nickname === b.nickname &&
    a.remark === b.remark &&
    a.faceUrl === b.faceUrl &&
    a.departmentName === b.departmentName &&
    a.position === b.position &&
    a.isFriend === b.isFriend
  );
}

export function friendRequestKey(item: FriendRequestItem): string {
  return item.requestId.length > 0 ? item.requestId : item.fromUserId;
}

export function friendRequestSameContent(a: FriendRequestItem, b: FriendRequestItem): boolean {
  return (
    a.requestId === b.requestId &&
    a.fromUserId === b.fromUserId &&
    a.fromNickname === b.fromNickname &&
    a.reqMsg === b.reqMsg &&
    a.handleResult === b.handleResult
  );
}

export function groupInfoKey(group: GroupInfo): string {
  return group.groupId;
}

export function groupInfoSameContent(a: GroupInfo, b: GroupInfo): boolean {
  return (
    a.groupId === b.groupId &&
    a.groupName === b.groupName &&
    a.memberCount === b.memberCount &&
    a.introduction === b.introduction
  );
}

export class ContactsCountSyncListener implements DataChangeListener {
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
