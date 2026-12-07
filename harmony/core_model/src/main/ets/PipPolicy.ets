// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface PipRationalAspect {
  numerator: number;
  denominator: number;
}

export class PipPolicy {
  public static shouldEnterPipOnBackground(
    inMeeting: boolean,
    connected: boolean,
    isSharingLocalScreen: boolean
  ): boolean {
    if (!inMeeting || !connected) {
      return false;
    }
    return !isSharingLocalScreen;
  }

  public static resolveAspectRatio(hasRemoteShare: boolean, isPortraitVideo: boolean): PipRationalAspect {
    if (hasRemoteShare) {
      return { numerator: 16, denominator: 9 };
    }
    if (isPortraitVideo) {
      return { numerator: 9, denominator: 16 };
    }
    return { numerator: 4, denominator: 3 };
  }
}
