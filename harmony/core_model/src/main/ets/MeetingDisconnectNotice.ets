// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from './AppStrings';

export enum MeetingDisconnectReason {
  USER_LEFT = 'user_left',
  HOST_ENDED = 'host_ended',
  REMOVED_BY_HOST = 'removed_by_host',
  DUPLICATE_IDENTITY = 'duplicate_identity',
  NETWORK_LOST = 'network_lost',
  AUTH_REVOKED = 'auth_revoked',
  ROOM_CLOSED = 'room_closed',
  UNKNOWN = 'unknown'
}

export class MeetingDisconnectNotice {
  public static classify(rawReasonCode: number, rawMessage: string): MeetingDisconnectReason {
    const lower: string = rawMessage.trim().toLowerCase();
    if (rawReasonCode === 1 || lower.includes('user_left') || lower.includes('client_initiated')) {
      return MeetingDisconnectReason.USER_LEFT;
    }
    if (rawReasonCode === 2 || lower.includes('duplicate')) {
      return MeetingDisconnectReason.DUPLICATE_IDENTITY;
    }
    if (rawReasonCode === 3 || lower.includes('removed') || lower.includes('kicked')) {
      return MeetingDisconnectReason.REMOVED_BY_HOST;
    }
    if (rawReasonCode === 4 || lower.includes('room_deleted') || lower.includes('room_closed')) {
      return MeetingDisconnectReason.ROOM_CLOSED;
    }
    if (lower.includes('host_ended') || lower.includes('ended by host')) {
      return MeetingDisconnectReason.HOST_ENDED;
    }
    if (lower.includes('token') || lower.includes('unauthorized') || lower.includes('401')) {
      return MeetingDisconnectReason.AUTH_REVOKED;
    }
    if (lower.includes('network') || lower.includes('ice') || lower.includes('timeout')) {
      return MeetingDisconnectReason.NETWORK_LOST;
    }
    return MeetingDisconnectReason.UNKNOWN;
  }

  public static format(reason: MeetingDisconnectReason, rawMessage: string = ''): string {
    switch (reason) {
      case MeetingDisconnectReason.USER_LEFT:
        return AppStrings.get('disconnect_user_left');
      case MeetingDisconnectReason.HOST_ENDED:
        return AppStrings.get('disconnect_host_ended');
      case MeetingDisconnectReason.REMOVED_BY_HOST:
        return AppStrings.get('disconnect_removed_by_host');
      case MeetingDisconnectReason.DUPLICATE_IDENTITY:
        return AppStrings.get('disconnect_duplicate_identity');
      case MeetingDisconnectReason.NETWORK_LOST:
        return AppStrings.get('disconnect_network_lost');
      case MeetingDisconnectReason.AUTH_REVOKED:
        return AppStrings.get('disconnect_auth_revoked');
      case MeetingDisconnectReason.ROOM_CLOSED:
        return AppStrings.get('disconnect_room_closed');
      default:
        return rawMessage.trim().length > 0
          ? AppStrings.format('disconnect_generic', rawMessage.trim())
          : AppStrings.get('status_disconnected');
    }
  }
}
