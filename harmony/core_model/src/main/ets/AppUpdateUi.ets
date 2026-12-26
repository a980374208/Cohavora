// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface AppUpdateInfo {
  updateAvailable: boolean;
  forceUpdate: boolean;
  latestVersionName: string;
  latestVersionCode: number;
  downloadUrl: string;
  mirrorUrls?: Array<string>;
  sha256Hex: string;
  signerSha256?: string;
  expectedSizeBytes?: number;
  bundleName?: string;
  abi?: string;
  releaseNotes: string;
  signatureVerified: boolean;
}

export enum AppUpdateCheckPhase {
  IDLE = 'idle',
  CHECKING = 'checking',
  UP_TO_DATE = 'up_to_date',
  AVAILABLE = 'available',
  DOWNLOADING = 'downloading',
  READY_TO_INSTALL = 'ready_to_install',
  ERROR = 'error'
}

export interface AppUpdateUiState {
  phase: AppUpdateCheckPhase;
  info: AppUpdateInfo | null;
  errorMessage: string;
  lastCheckedAtMs: number;
  downloadProgressPct?: number;
  downloadedFilePath?: string;
  sourceLabel?: string;
}

export function createIdleAppUpdateUiState(): AppUpdateUiState {
  return {
    phase: AppUpdateCheckPhase.IDLE,
    info: null,
    errorMessage: '',
    lastCheckedAtMs: 0,
    downloadProgressPct: 0,
    downloadedFilePath: '',
    sourceLabel: ''
  };
}
