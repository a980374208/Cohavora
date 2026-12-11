// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum CallType {
  AUDIO = 'audio',
  VIDEO = 'video'
}

export enum CallPhase {
  IDLE = 'idle',
  OUTGOING_RINGING = 'outgoing_ringing',
  INCOMING_RINGING = 'incoming_ringing',
  CONNECTING = 'connecting',
  CONNECTED = 'connected',
  ENDING = 'ending',
  ENDED = 'ended'
}

export interface CallInviteMessage {
  callId: string;
  roomName: string;
  livekitUrl: string;
  livekitToken: string;
  e2eeRequired: boolean;
  callerUserId: string;
  callerNickname: string;
  callerFaceUrl: string;
  calleeUserId: string;
  calleeNickname: string;
  callType: CallType;
  createdAtMs: number;
  timeoutSeconds: number;
  endReason: string;
  isMeetingInvite?: boolean;
  meetingTitle?: string;
  keyOffer?: string;
  keyRoomSid?: string;
  expiresAtMs?: number;
}

export interface CallSession {
  callId: string;
  roomName: string;
  livekitUrl: string;
  livekitToken: string;
  e2eeRequired: boolean;
  peerUserId: string;
  peerNickname: string;
  peerFaceUrl: string;
  callType: CallType;
  phase: CallPhase;
  isIncoming: boolean;
  startedAtMs: number;
  connectedAtMs: number;
  endReason: string;
  isMeetingInvite?: boolean;
  meetingTitle?: string;
  e2eeEnabled?: boolean;
  keyOffer?: string;
  keyRoomSid?: string;
  expiresAtMs?: number;
  meetingId?: string;
  callerUserId?: string;
  calleeUserId?: string;
}

export interface IncomingCallBannerState {
  visible: boolean;
  callId: string;
  callerUserId: string;
  callerName: string;
  callerFaceUrl: string;
  callType: CallType;
  receivedAtMs: number;
  isMeetingInvite?: boolean;
  meetingTitle?: string;
  e2eeEnabled?: boolean;
  e2eeRequired?: boolean;
  meetingId?: string;
  calleeUserId?: string;
  keyOffer?: string;
  keyRoomSid?: string;
  expiresAtMs?: number;
}

export function createIdleCallSession(): CallSession {
  return {
    callId: '',
    roomName: '',
    livekitUrl: '',
    livekitToken: '',
    e2eeRequired: false,
    peerUserId: '',
    peerNickname: '',
    peerFaceUrl: '',
    callType: CallType.VIDEO,
    phase: CallPhase.IDLE,
    isIncoming: false,
    startedAtMs: 0,
    connectedAtMs: 0,
    endReason: ''
  };
}
