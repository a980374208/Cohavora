// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum AppLanguage {
  SYSTEM = 'system',
  ZH_CN = 'zh',
  EN_US = 'en'
}

export class AppLocale {
  public static resolveLanguageCode(preference: AppLanguage, systemLocaleHint: string = ''): 'zh' | 'en' {
    if (preference === AppLanguage.ZH_CN) {
      return 'zh';
    }
    if (preference === AppLanguage.EN_US) {
      return 'en';
    }
    const hint: string = systemLocaleHint.trim().toLowerCase();
    if (hint.startsWith('en')) {
      return 'en';
    }
    if (hint.startsWith('zh')) {
      return 'zh';
    }
    try {
      const resolved: string = Intl.DateTimeFormat().resolvedOptions().locale.toLowerCase();
      if (resolved.startsWith('en')) {
        return 'en';
      }
      if (resolved.startsWith('zh')) {
        return 'zh';
      }
    } catch (_) {
      // Fall back to Simplified Chinese default matching Android/desktop locale defaults.
    }
    return 'zh';
  }

  public static appLanguageFromStorage(raw: string | undefined): AppLanguage {
    if (raw === AppLanguage.ZH_CN) {
      return AppLanguage.ZH_CN;
    }
    if (raw === AppLanguage.EN_US) {
      return AppLanguage.EN_US;
    }
    return AppLanguage.SYSTEM;
  }

  public static formatClockTime(timestampMs: number): string {
    if (timestampMs <= 0) {
      return '--:--';
    }
    const d: Date = new Date(timestampMs);
    const hh: string = d.getHours().toString().padStart(2, '0');
    const mm: string = d.getMinutes().toString().padStart(2, '0');
    return `${hh}:${mm}`;
  }

  public static formatMonthDayTime(timestampMs: number): string {
    if (timestampMs <= 0) {
      return '--';
    }
    const d: Date = new Date(timestampMs);
    const mon: string = (d.getMonth() + 1).toString().padStart(2, '0');
    const day: string = d.getDate().toString().padStart(2, '0');
    const hh: string = d.getHours().toString().padStart(2, '0');
    const mm: string = d.getMinutes().toString().padStart(2, '0');
    return `${mon}-${day} ${hh}:${mm}`;
  }

  public static formatDurationMs(durationMs: number): string {
    const totalSeconds: number = Math.max(0, Math.floor(durationMs / 1000));
    const hours: number = Math.floor(totalSeconds / 3600);
    const minutes: number = Math.floor((totalSeconds % 3600) / 60);
    const seconds: number = totalSeconds % 60;
    const mm: string = minutes.toString().padStart(2, '0');
    const ss: string = seconds.toString().padStart(2, '0');
    if (hours > 0) {
      return `${hours}:${mm}:${ss}`;
    }
    return `${mm}:${ss}`;
  }
}
