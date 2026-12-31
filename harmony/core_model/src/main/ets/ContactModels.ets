// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface ContactUser {
  userId: string;
  account?: string;
  nickname: string;
  remark: string;
  faceUrl: string;
  phoneNumber: string;
  email: string;
  departmentId: string;
  departmentName: string;
  position: string;
  isFriend: boolean;
  signature?: string;
  personalMeetingId?: string;
  groupIds?: Array<string>;
  isBlocked?: boolean;
  isFavorite?: boolean;
  isIntimate?: boolean;
}

export enum FriendRequestStatus {
  PENDING = 0,
  ACCEPTED = 1,
  REJECTED = -1
}

export interface FriendRequestItem {
  requestId: string;
  fromUserId: string;
  fromNickname: string;
  fromFaceUrl: string;
  toUserId: string;
  reqMsg: string;
  handleResult: FriendRequestStatus;
  createdAtMs: number;
}

export interface GroupInfo {
  groupId: string;
  groupName: string;
  faceUrl: string;
  ownerUserId: string;
  memberCount: number;
  introduction: string;
  notification: string;
}

export interface ContactDirectorySnapshot {
  friends: Array<ContactUser>;
  friendRequests: Array<FriendRequestItem>;
  groups: Array<GroupInfo>;
  syncedAtMs: number;
}

export function contactDisplayName(user: ContactUser): string {
  if (user.remark.trim().length > 0) {
    return user.remark;
  }
  if (user.nickname.trim().length > 0) {
    return user.nickname;
  }
  if (user.account !== undefined && user.account.trim().length > 0) {
    return user.account;
  }
  return user.userId;
}
