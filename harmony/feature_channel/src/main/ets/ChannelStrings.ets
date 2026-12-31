// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings, UserPresenceStatus } from 'core_model';

/**
 * ASCII-only bilingual string accessor for feature_channel reading registered
 * entries from core_model AppStrings.
 */
export class ChannelStrings {
  public static tr(key: string, langCode: string = AppStrings.currentLanguageCode()): string {
    return AppStrings.getForLang(key, langCode);
  }

  public static fmt(
    key: string,
    langCode: string,
    ...args: Array<string | number>
  ): string {
    let text: string = AppStrings.getForLang(key, langCode);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }

  public static presenceLabel(
    status: UserPresenceStatus,
    langCode: string = AppStrings.currentLanguageCode()
  ): string {
    if (status === UserPresenceStatus.ONLINE) {
      return AppStrings.getForLang('status_online', langCode);
    }
    if (status === UserPresenceStatus.IN_MEETING) {
      return AppStrings.getForLang('status_in_meeting', langCode);
    }
    if (status === UserPresenceStatus.BUSY) {
      return AppStrings.getForLang('status_busy', langCode);
    }
    return AppStrings.getForLang('status_offline', langCode);
  }

  public static stickerLabel(
    rawKey: string,
    langCode: string = AppStrings.currentLanguageCode()
  ): string {
    const key: string = rawKey.trim().toLowerCase();
    if (key === 'fist_pump') {
      return AppStrings.getForLang('ch_sticker_fist_pump', langCode);
    }
    if (key === 'laugh_slap') {
      return AppStrings.getForLang('ch_sticker_laugh_slap', langCode);
    }
    if (key === 'fire_hype') {
      return AppStrings.getForLang('ch_sticker_fire_hype', langCode);
    }
    if (key === 'heart_pulse') {
      return AppStrings.getForLang('ch_sticker_heart_pulse', langCode);
    }
    if (key === 'party_cheers') {
      return AppStrings.getForLang('ch_sticker_party_cheers', langCode);
    }
    if (key === 'peek_eyes') {
      return AppStrings.getForLang('ch_sticker_peek_eyes', langCode);
    }
    if (key === 'trophy_gg') {
      return AppStrings.getForLang('ch_sticker_trophy_gg', langCode);
    }
    if (key === 'sleep_fish') {
      return AppStrings.getForLang('ch_sticker_sleep_fish', langCode);
    }
    const clean: string = rawKey.trim();
    if (clean.length > 0) {
      return clean;
    }
    return AppStrings.getForLang('ch_sticker_fallback', langCode);
  }

  public static exposeVoicePresenceTitle(
    langCode: string = AppStrings.currentLanguageCode()
  ): string {
    return AppStrings.getForLang('ch_expose_voice_presence_title', langCode);
  }

  public static exposeVoicePresenceSubtitle(
    langCode: string = AppStrings.currentLanguageCode()
  ): string {
    return AppStrings.getForLang('ch_expose_voice_presence_subtitle', langCode);
  }
}
