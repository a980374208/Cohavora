// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum MediaIntentAction {
  TOGGLE_MICROPHONE = 0,
  TOGGLE_CAMERA = 1,
  TOGGLE_SCREEN_SHARE = 2,
  SWITCH_CAMERA = 3,
  SET_SPEAKER_ROUTE = 4,
  TOGGLE_RECORDING = 5
}

export interface MediaIntentOutcome {
  allowed: boolean;
  effectiveValue: boolean;
  reasonCode: number;
  reasonMessage: string;
  requiresPermissionPrompt: boolean;
}
