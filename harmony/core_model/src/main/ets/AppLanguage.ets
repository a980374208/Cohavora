// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum AppLanguage {
  SYSTEM = 'system',
  ZH_CN = 'zh',
  EN_US = 'en',
  ZH_TW = 'zh_TW',
  JA_JP = 'ja_JP',
  DE_DE = 'de_DE',
  ES_ES = 'es_ES',
  FR_FR = 'fr_FR',
  IT_IT = 'it_IT',
  KO_KR = 'ko_KR',
  PT_BR = 'pt_BR',
  RU_RU = 'ru_RU',
  TR_TR = 'tr_TR',
  PL_PL = 'pl_PL',
  CS_CZ = 'cs_CZ',
  AR_SA = 'ar_SA',
  VI_VN = 'vi_VN',
  ID_ID = 'id_ID'
}

export interface AppLanguageOption {
  value: AppLanguage;
  choiceId: string;
  canonicalId: string;
  ohosCode: string;
  bcp47Tag: string;
  ohosPrefTag: string;
  endonym: string;
  englishName: string;
}

export const SUPPORTED_APP_LANGUAGES: Array<AppLanguageOption> = [
  { value: AppLanguage.EN_US, choiceId: 'en_us', canonicalId: 'en_US', ohosCode: 'en', bcp47Tag: 'en-US', ohosPrefTag: 'en-Latn-US', endonym: 'English', englishName: 'English' },
  { value: AppLanguage.ZH_CN, choiceId: 'zh_cn', canonicalId: 'zh_CN', ohosCode: 'zh', bcp47Tag: 'zh-CN', ohosPrefTag: 'zh-Hans', endonym: '简体中文', englishName: 'Simplified Chinese' },
  { value: AppLanguage.ZH_TW, choiceId: 'zh_tw', canonicalId: 'zh_TW', ohosCode: 'zh_TW', bcp47Tag: 'zh-TW', ohosPrefTag: 'zh-Hant', endonym: '繁體中文', englishName: 'Traditional Chinese' },
  { value: AppLanguage.JA_JP, choiceId: 'ja_jp', canonicalId: 'ja_JP', ohosCode: 'ja_JP', bcp47Tag: 'ja-JP', ohosPrefTag: 'ja', endonym: '日本語', englishName: 'Japanese' },
  { value: AppLanguage.DE_DE, choiceId: 'de_de', canonicalId: 'de_DE', ohosCode: 'de_DE', bcp47Tag: 'de-DE', ohosPrefTag: 'de', endonym: 'Deutsch', englishName: 'German' },
  { value: AppLanguage.ES_ES, choiceId: 'es_es', canonicalId: 'es_ES', ohosCode: 'es_ES', bcp47Tag: 'es-ES', ohosPrefTag: 'es', endonym: 'Español', englishName: 'Spanish' },
  { value: AppLanguage.FR_FR, choiceId: 'fr_fr', canonicalId: 'fr_FR', ohosCode: 'fr_FR', bcp47Tag: 'fr-FR', ohosPrefTag: 'fr', endonym: 'Français', englishName: 'French' },
  { value: AppLanguage.IT_IT, choiceId: 'it_it', canonicalId: 'it_IT', ohosCode: 'it_IT', bcp47Tag: 'it-IT', ohosPrefTag: 'it', endonym: 'Italiano', englishName: 'Italian' },
  { value: AppLanguage.KO_KR, choiceId: 'ko_kr', canonicalId: 'ko_KR', ohosCode: 'ko_KR', bcp47Tag: 'ko-KR', ohosPrefTag: 'ko', endonym: '한국어', englishName: 'Korean' },
  { value: AppLanguage.PT_BR, choiceId: 'pt_br', canonicalId: 'pt_BR', ohosCode: 'pt_BR', bcp47Tag: 'pt-BR', ohosPrefTag: 'pt-BR', endonym: 'Português (Brasil)', englishName: 'Portuguese (Brazil)' },
  { value: AppLanguage.RU_RU, choiceId: 'ru_ru', canonicalId: 'ru_RU', ohosCode: 'ru_RU', bcp47Tag: 'ru-RU', ohosPrefTag: 'ru', endonym: 'Русский', englishName: 'Russian' },
  { value: AppLanguage.TR_TR, choiceId: 'tr_tr', canonicalId: 'tr_TR', ohosCode: 'tr_TR', bcp47Tag: 'tr-TR', ohosPrefTag: 'tr', endonym: 'Türkçe', englishName: 'Turkish' },
  { value: AppLanguage.PL_PL, choiceId: 'pl_pl', canonicalId: 'pl_PL', ohosCode: 'pl_PL', bcp47Tag: 'pl-PL', ohosPrefTag: 'pl', endonym: 'Polski', englishName: 'Polish' },
  { value: AppLanguage.CS_CZ, choiceId: 'cs_cz', canonicalId: 'cs_CZ', ohosCode: 'cs_CZ', bcp47Tag: 'cs-CZ', ohosPrefTag: 'cs', endonym: 'Čeština', englishName: 'Czech' },
  { value: AppLanguage.AR_SA, choiceId: 'ar_sa', canonicalId: 'ar_SA', ohosCode: 'ar_SA', bcp47Tag: 'ar-SA', ohosPrefTag: 'ar', endonym: 'العربية', englishName: 'Arabic' },
  { value: AppLanguage.VI_VN, choiceId: 'vi_vn', canonicalId: 'vi_VN', ohosCode: 'vi_VN', bcp47Tag: 'vi-VN', ohosPrefTag: 'vi', endonym: 'Tiếng Việt', englishName: 'Vietnamese' },
  { value: AppLanguage.ID_ID, choiceId: 'id_id', canonicalId: 'id_ID', ohosCode: 'id_ID', bcp47Tag: 'id-ID', ohosPrefTag: 'id', endonym: 'Bahasa Indonesia', englishName: 'Indonesian' }
];

function matchCodeFromLocaleHint(raw: string): string {
  const norm: string = raw.trim().toLowerCase().replace(/-/g, '_');
  if (norm.length === 0) {
    return '';
  }
  if (norm === 'zh_tw' || norm === 'zh_hant' || norm === 'zh_hk' || norm === 'zh_mo' || norm.startsWith('zh_hant_')) {
    return 'zh_TW';
  }
  if (norm === 'zh' || norm.startsWith('zh_')) {
    return 'zh';
  }
  if (norm === 'en' || norm.startsWith('en_')) {
    return 'en';
  }
  if (norm === 'ja' || norm.startsWith('ja_')) return 'ja_JP';
  if (norm === 'de' || norm.startsWith('de_')) return 'de_DE';
  if (norm === 'es' || norm.startsWith('es_')) return 'es_ES';
  if (norm === 'fr' || norm.startsWith('fr_')) return 'fr_FR';
  if (norm === 'it' || norm.startsWith('it_')) return 'it_IT';
  if (norm === 'ko' || norm.startsWith('ko_')) return 'ko_KR';
  if (norm === 'pt' || norm.startsWith('pt_')) return 'pt_BR';
  if (norm === 'ru' || norm.startsWith('ru_')) return 'ru_RU';
  if (norm === 'tr' || norm.startsWith('tr_')) return 'tr_TR';
  if (norm === 'pl' || norm.startsWith('pl_')) return 'pl_PL';
  if (norm === 'cs' || norm.startsWith('cs_')) return 'cs_CZ';
  if (norm === 'ar' || norm.startsWith('ar_')) return 'ar_SA';
  if (norm === 'vi' || norm.startsWith('vi_')) return 'vi_VN';
  if (norm === 'id' || norm.startsWith('id_') || norm === 'in' || norm.startsWith('in_')) return 'id_ID';
  return '';
}

export class AppLocale {
  public static resolveLanguageCode(preference: AppLanguage, systemLocaleHint: string = ''): string {
    if (preference !== AppLanguage.SYSTEM) {
      return preference;
    }
    const hintMatched: string = matchCodeFromLocaleHint(systemLocaleHint);
    if (hintMatched.length > 0) {
      return hintMatched;
    }
    try {
      const resolved: string = Intl.DateTimeFormat().resolvedOptions().locale;
      const intlMatched: string = matchCodeFromLocaleHint(resolved);
      if (intlMatched.length > 0) {
        return intlMatched;
      }
    } catch (_) {
      // Fall back to Simplified Chinese default matching Android/desktop locale defaults.
    }
    return 'zh';
  }

  public static appLanguageFromStorage(raw: string | undefined): AppLanguage {
    if (raw === undefined) {
      return AppLanguage.SYSTEM;
    }
    const code: string = matchCodeFromLocaleHint(raw);
    if (code.length === 0) {
      return AppLanguage.SYSTEM;
    }
    for (let i: number = 0; i < SUPPORTED_APP_LANGUAGES.length; i++) {
      if (SUPPORTED_APP_LANGUAGES[i].ohosCode === code) {
        return SUPPORTED_APP_LANGUAGES[i].value;
      }
    }
    return AppLanguage.SYSTEM;
  }

  public static optionForCode(code: string): AppLanguageOption {
    for (let i: number = 0; i < SUPPORTED_APP_LANGUAGES.length; i++) {
      if (SUPPORTED_APP_LANGUAGES[i].ohosCode === code) {
        return SUPPORTED_APP_LANGUAGES[i];
      }
    }
    return SUPPORTED_APP_LANGUAGES[0];
  }

  public static preferredOhosLanguageTag(preference: AppLanguage): string {
    if (preference === AppLanguage.SYSTEM) {
      return 'default';
    }
    return AppLocale.optionForCode(preference).ohosPrefTag;
  }

  public static bcp47TagForCode(code: string): string {
    return AppLocale.optionForCode(code).bcp47Tag;
  }

  public static canonicalIdForCode(code: string): string {
    return AppLocale.optionForCode(code).canonicalId;
  }

  public static englishNameForCode(code: string): string {
    return AppLocale.optionForCode(code).englishName;
  }

  public static endonymForCode(code: string): string {
    return AppLocale.optionForCode(code).endonym;
  }

  public static rawFileNameForCode(code: string): string {
    return `${AppLocale.optionForCode(code).canonicalId}.json`;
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
