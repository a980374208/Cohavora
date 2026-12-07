// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum MeetingWindowOrientationMode {
  AUTO_UNSPECIFIED = 'auto',
  PORTRAIT_LOCKED = 'portrait',
  LANDSCAPE_IMMERSIVE = 'landscape'
}

export class MeetingOrientationPolicy {
  public static resolveOrientation(
    inMeeting: boolean,
    _hasActiveScreenShare: boolean,
    landscapeRequested: boolean
  ): MeetingWindowOrientationMode {
    if (!inMeeting) {
      return MeetingWindowOrientationMode.PORTRAIT_LOCKED;
    }
    if (landscapeRequested) {
      return MeetingWindowOrientationMode.LANDSCAPE_IMMERSIVE;
    }
    return MeetingWindowOrientationMode.PORTRAIT_LOCKED;
  }
}
