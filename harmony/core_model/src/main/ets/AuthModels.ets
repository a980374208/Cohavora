// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface UserProfile {
  userId: string;
  account?: string;
  nickname: string;
  faceUrl: string;
  phoneNumber: string;
  email: string;
  departmentName: string;
  position: string;
  signature?: string;
  personalMeetingId?: string;
}

export interface ActiveSessionInfo {
  sessionId: string;
  deviceId: string;
  deviceName: string;
  appVersion: string;
  platform: string;
  platformGroup: string;
  createdAtMs: number;
  lastActiveAtMs: number;
  isCurrent: boolean;
  online: boolean;
}

export interface RefreshTokenResult {
  accessToken: string;
  refreshToken: string;
  sessionId: string;
  tokenVersion: number;
  accessTokenExpiresAtMs: number;
  refreshTokenExpiresAtMs: number;
  serverTimeMs: number;
}

export interface AuthSession {
  serverBaseUrl: string;
  userId: string;
  account?: string;
  imToken: string;
  chatToken: string;
  nickname: string;
  faceUrl: string;
  expiresAtMs: number;
  allowHttpCleartext: boolean;
  refreshToken?: string;
  sessionId?: string;
  tokenVersion?: number;
  accessIssuedAtMs?: number;
  accessTokenExpiresAtMs?: number;
  refreshTokenExpiresAtMs?: number;
  serverClockOffsetMs?: number;
  initialActiveSessions?: Array<ActiveSessionInfo>;
  isGuest?: boolean;
  isLocalOnlyGuest?: boolean;
}

export function isGuestAuthSession(session: AuthSession | null | undefined): boolean {
  if (session === null || session === undefined) {
    return false;
  }
  return session.isGuest === true ||
    session.isLocalOnlyGuest === true ||
    session.userId.startsWith('guest_') ||
    session.imToken.length === 0 ||
    session.imToken.startsWith('guest_token_');
}

export function isLocalOnlyGuestAuthSession(session: AuthSession | null | undefined): boolean {
  if (session === null || session === undefined) {
    return false;
  }
  return session.isLocalOnlyGuest === true ||
    session.imToken.length === 0 ||
    session.imToken.startsWith('guest_token_');
}

export interface CaptchaChallenge {
  captchaId: string;
  imageBase64: string;
  expiresInSeconds: number;
}

export interface PasswordPolicy {
  minLength: number;
  requireDigit: boolean;
  requireLetter: boolean;
  requireSpecial: boolean;
}

export interface RegisterAccountRequest {
  areaCode: string;
  phoneNumber: string;
  account: string;
  nickname: string;
  password: string;
  verifyCode: string;
  captchaId: string;
  captchaCode: string;
}

export interface AccountInfoUpdateRequest {
  nickname?: string;
  faceUrl?: string;
  email?: string;
}

export function createEmptyUserProfile(userId: string = ''): UserProfile {
  return {
    userId: userId,
    nickname: userId,
    faceUrl: '',
    phoneNumber: '',
    email: '',
    departmentName: '',
    position: ''
  };
}
