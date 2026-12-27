// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum AppearanceMode {
  SYSTEM = 'system',
  OBSIDIAN = 'obsidian',
  TEAL = 'teal',
  BUSINESS_LIGHT = 'business_light'
}

export function appearanceModeFromStorage(raw: string | undefined): AppearanceMode {
  if (raw === AppearanceMode.SYSTEM) {
    return AppearanceMode.SYSTEM;
  }
  if (raw === AppearanceMode.OBSIDIAN) {
    return AppearanceMode.OBSIDIAN;
  }
  if (raw === AppearanceMode.TEAL) {
    return AppearanceMode.TEAL;
  }
  if (raw === AppearanceMode.BUSINESS_LIGHT) {
    return AppearanceMode.BUSINESS_LIGHT;
  }
  return AppearanceMode.SYSTEM;
}
