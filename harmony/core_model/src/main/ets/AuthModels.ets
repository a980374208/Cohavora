// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface UserProfile {
  userId: string;
  nickname: string;
  faceUrl: string;
  phoneNumber: string;
  email: string;
  departmentName: string;
  position: string;
  signature?: string;
  personalMeetingId?: string;
}

export interface AuthSession {
  serverBaseUrl: string;
  userId: string;
  imToken: string;
  chatToken: string;
  nickname: string;
  faceUrl: string;
  expiresAtMs: number;
  allowHttpCleartext: boolean;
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
