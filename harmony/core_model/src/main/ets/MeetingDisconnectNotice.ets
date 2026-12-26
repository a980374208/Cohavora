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

export type NativeDisconnectKindResolver = (rawReasonCode: number, rawMessage: string) => string;

export class MeetingDisconnectNotice {
  private static nativeKindResolver: NativeDisconnectKindResolver | null = null;

  public static setNativeKindResolver(resolver: NativeDisconnectKindResolver | null): void {
    MeetingDisconnectNotice.nativeKindResolver = resolver;
  }

  private static mapWireKind(wireKind: string): MeetingDisconnectReason | null {
    switch (wireKind.trim().toLowerCase()) {
      case 'user_left':
        return MeetingDisconnectReason.USER_LEFT;
      case 'host_ended':
        return MeetingDisconnectReason.HOST_ENDED;
      case 'removed_by_host':
        return MeetingDisconnectReason.REMOVED_BY_HOST;
      case 'duplicate_identity':
        return MeetingDisconnectReason.DUPLICATE_IDENTITY;
      case 'network_lost':
        return MeetingDisconnectReason.NETWORK_LOST;
      case 'auth_revoked':
        return MeetingDisconnectReason.AUTH_REVOKED;
      case 'room_closed':
        return MeetingDisconnectReason.ROOM_CLOSED;
      case 'unknown':
        return MeetingDisconnectReason.UNKNOWN;
      default:
        return null;
    }
  }

  public static shouldSendBestEffortLeave(reason: MeetingDisconnectReason): boolean {
    return reason !== MeetingDisconnectReason.USER_LEFT &&
      reason !== MeetingDisconnectReason.DUPLICATE_IDENTITY;
  }

  public static classify(rawReasonCode: number, rawMessage: string): MeetingDisconnectReason {
    const resolver: NativeDisconnectKindResolver | null = MeetingDisconnectNotice.nativeKindResolver;
    if (resolver !== null) {
      try {
        const mapped: MeetingDisconnectReason | null = MeetingDisconnectNotice.mapWireKind(
          resolver(rawReasonCode, rawMessage)
        );
        if (mapped !== null) {
          return mapped;
        }
      } catch (_err) {
        // Pure unit tests without native NAPI fall through to the isomorphic classifier below.
      }
    }
    const normalized: string = rawMessage.trim().toUpperCase().replace(/[-\s]+/g, '_');
    // 1. Exact livekit::ToString(RoomDisconnectReason) standard markers take precedence.
    switch (normalized) {
      case 'USER_LEAVE':
      case 'USER_LEFT':
      case 'CLIENT_INITIATED':
        return MeetingDisconnectReason.USER_LEFT;
      case 'NETWORK_ERROR':
      case 'SERVER_SHUTDOWN':
      case 'SIGNAL_CLOSE':
      case 'CONNECTION_TIMEOUT':
      case 'MEDIA_FAILURE':
        return MeetingDisconnectReason.NETWORK_LOST;
      case 'DUPLICATE_IDENTITY':
        return MeetingDisconnectReason.DUPLICATE_IDENTITY;
      case 'PARTICIPANT_REMOVED':
      case 'REMOVED_BY_HOST':
        return MeetingDisconnectReason.REMOVED_BY_HOST;
      case 'ROOM_DELETED':
      case 'ROOM_CLOSED':
        return MeetingDisconnectReason.ROOM_CLOSED;
      case 'HOST_ENDED':
        return MeetingDisconnectReason.HOST_ENDED;
      case 'AUTH_REVOKED':
        return MeetingDisconnectReason.AUTH_REVOKED;
      default:
        break;
    }

    // 2. Numeric fallback strictly aligned with livekit::RoomDisconnectReason (src/core/participant.h):
    //    Unknown=0, UserLeave=1, NetworkError=2, ServerShutdown=3,
    //    DuplicateIdentity=4, ParticipantRemoved=5, RoomDeleted=6, RoomClosed=7,
    //    SignalClose=11, ConnectionTimeout=15, MediaFailure=16.
    switch (rawReasonCode) {
      case 1:
        return MeetingDisconnectReason.USER_LEFT;
      case 2:
      case 3:
      case 11:
      case 15:
      case 16:
        return MeetingDisconnectReason.NETWORK_LOST;
      case 4:
        return MeetingDisconnectReason.DUPLICATE_IDENTITY;
      case 5:
        return MeetingDisconnectReason.REMOVED_BY_HOST;
      case 6:
      case 7:
        return MeetingDisconnectReason.ROOM_CLOSED;
      default:
        break;
    }

    // 3. Free-form detail fallback (e.g. onError with reason=0).
    const lower: string = rawMessage.trim().toLowerCase();
    if (lower.includes('user_leave') || lower.includes('user_left') || lower.includes('client_initiated')) {
      return MeetingDisconnectReason.USER_LEFT;
    }
    if (lower.includes('duplicate')) {
      return MeetingDisconnectReason.DUPLICATE_IDENTITY;
    }
    if (lower.includes('removed') || lower.includes('kicked')) {
      return MeetingDisconnectReason.REMOVED_BY_HOST;
    }
    if (lower.includes('room_deleted') || lower.includes('room_closed')) {
      return MeetingDisconnectReason.ROOM_CLOSED;
    }
    if (lower.includes('host_ended') || lower.includes('ended by host')) {
      return MeetingDisconnectReason.HOST_ENDED;
    }
    if (lower.includes('token') || lower.includes('unauthorized') || lower.includes('401')) {
      return MeetingDisconnectReason.AUTH_REVOKED;
    }
    if (
      lower.includes('server_shutdown') ||
      lower.includes('network') ||
      lower.includes('ice') ||
      lower.includes('timeout') ||
      lower.includes('signal_close') ||
      lower.includes('media_failure')
    ) {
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
