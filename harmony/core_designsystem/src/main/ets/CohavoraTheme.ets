// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode } from 'core_model';

export const COHAVORA_EFFECT_KEY: string = 'cohavora_visual_effect';
export const COHAVORA_CUSTOM_THEME_NAME_KEY: string = 'cohavora_custom_theme_name';
export const COHAVORA_CUSTOM_THEME_REV_KEY: string = 'cohavora_custom_theme_rev';
export const COHAVORA_CUSTOM_THEME_LOADED_KEY: string = 'cohavora_custom_theme_loaded';
export const COHAVORA_CUSTOM_THEME_TONE_POLICY_KEY: string = 'cohavora_custom_theme_tone_policy';
export const COHAVORA_CUSTOM_THEME_BG_RGB_KEY: string = 'cohavora_custom_theme_bg_rgb';
export const COHAVORA_CUSTOM_THEME_MEAN_LUMA_KEY: string = 'cohavora_custom_theme_mean_luma';
export const COHAVORA_USER_THEME_MODE_KEY: string = 'cohavora_user_appearance_mode';
export const COHAVORA_THEME_MODE_KEY: string = 'cohavora_appearance_mode';
export const COHAVORA_VISUAL_EFFECT_MODES: Array<string> = [
  'off',
  'nebula',
  // code 2 (legacy 'moonlight') is reserved and falls back to 'nebula' (1)
  'tide',
  'aurora',
  'orbit',
  'bokeh',
  'contours',
  'custom'
];
export const COHAVORA_BOTTOM_INSET_VP_KEY: string = 'cohavora_bottom_avoid_inset_vp';
export const COHAVORA_TOP_INSET_VP_KEY: string = 'cohavora_top_avoid_inset_vp';
export const COHAVORA_WINDOW_WIDTH_VP_KEY: string = 'cohavora_window_width_vp';
export const COHAVORA_IS_EXPANDED_LAYOUT_KEY: string = 'cohavora_is_expanded_layout';
export const EXPANDED_LAYOUT_BREAKPOINT_VP: number = 600;

export interface CohavoraPalette {
  mode: AppearanceMode;
  isDark: boolean;
  bg: string;
  surface: string;
  surfaceAlt: string;
  surfaceTonal: string;
  border: string;
  text: string;
  textSub: string;
  textMuted: string;
  accent: string;
  accent2: string;
  accentSoft: string;
  onAccent: string;
  danger: string;
  dangerSoft: string;
  success: string;
  successSoft: string;
  warning: string;
  warningSoft: string;
  stageBg: string;
  stageCard: string;
  glassBg: string;
  glassBorder: string;
}

export const OBSIDIAN_PALETTE: CohavoraPalette = {
  mode: AppearanceMode.OBSIDIAN,
  isDark: true,
  bg: '#FF0D1117',
  surface: '#FF161C26',
  surfaceAlt: '#FF1E2634',
  surfaceTonal: '#FF182A3C',
  border: '#18FFFFFF',
  text: '#FFF0F6FC',
  textSub: '#FFB1BAC7',
  textMuted: '#FF7D8899',
  accent: '#FF58B4FF',
  accent2: '#FF2DD4BF',
  accentSoft: '#2E58B4FF',
  onAccent: '#FF061826',
  danger: '#FFFF6B78',
  dangerSoft: '#29FF6B78',
  success: '#FF4ADE80',
  successSoft: '#294ADE80',
  warning: '#FFFBBF24',
  warningSoft: '#29FBBF24',
  stageBg: '#FF070A0F',
  stageCard: '#FF141C27',
  glassBg: '#E0181F2B',
  glassBorder: '#24FFFFFF'
};

export const TEAL_PALETTE: CohavoraPalette = {
  mode: AppearanceMode.TEAL,
  isDark: false,
  bg: '#FFEFF6F3',
  surface: '#FFFFFFFF',
  surfaceAlt: '#FFE3EFEA',
  surfaceTonal: '#FFD4ECE4',
  border: '#FFCDE0D9',
  text: '#FF13241F',
  textSub: '#FF436158',
  textMuted: '#FF6C877F',
  accent: '#FF0D7A67',
  accent2: '#FF29A69B',
  accentSoft: '#FFD7EFE8',
  onAccent: '#FFFFFFFF',
  danger: '#FFD9363E',
  dangerSoft: '#FFFDEBEC',
  success: '#FF15803D',
  successSoft: '#FFE6F6EC',
  warning: '#FFB45309',
  warningSoft: '#FFFEF3C7',
  stageBg: '#FF12241F',
  stageCard: '#FF1D352E',
  glassBg: '#F0FFFFFF',
  glassBorder: '#FFCDE0D9'
};

export const BUSINESS_LIGHT_PALETTE: CohavoraPalette = {
  mode: AppearanceMode.BUSINESS_LIGHT,
  isDark: false,
  bg: '#FFF5F7FA',
  surface: '#FFFFFFFF',
  surfaceAlt: '#FFEEF1F6',
  surfaceTonal: '#FFEAF3FF',
  border: '#FFDFE3E8',
  text: '#FF1F2329',
  textSub: '#FF4E5969',
  textMuted: '#FF788292',
  accent: '#FF0969DA',
  accent2: '#FF0759B8',
  accentSoft: '#FFEAF3FF',
  onAccent: '#FFFFFFFF',
  danger: '#FFD9363E',
  dangerSoft: '#FFFDEBEC',
  success: '#FF15803D',
  successSoft: '#FFE8F5EE',
  warning: '#FFB45309',
  warningSoft: '#FFFEF3C7',
  stageBg: '#FF121820',
  stageCard: '#FF1F2733',
  glassBg: '#F2FFFFFF',
  glassBorder: '#FFDFE3E8'
};

export function paletteForMode(mode: AppearanceMode): CohavoraPalette {
  switch (mode) {
    case AppearanceMode.OBSIDIAN:
      return OBSIDIAN_PALETTE;
    case AppearanceMode.BUSINESS_LIGHT:
      return BUSINESS_LIGHT_PALETTE;
    default:
      return TEAL_PALETTE;
  }
}

export class CohavoraTheme {
  private static toneResolver: ((userTone: number, tonePolicy: number, bgRgb: number, meanLuma: number) => number) | null = null;

  public static setToneResolver(
    fn: ((userTone: number, tonePolicy: number, bgRgb: number, meanLuma: number) => number) | null
  ): void {
    CohavoraTheme.toneResolver = fn;
    CohavoraTheme.syncEffectiveAppearanceMode();
  }

  public static initDefaults(
    mode: AppearanceMode = AppearanceMode.TEAL,
    topInsetVp: number = 0,
    bottomInsetVp: number = 0
  ): void {
    AppStorage.setOrCreate(COHAVORA_USER_THEME_MODE_KEY, mode);
    AppStorage.setOrCreate(COHAVORA_THEME_MODE_KEY, mode);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_LOADED_KEY, false);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_TONE_POLICY_KEY, 0);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_BG_RGB_KEY, 0);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_MEAN_LUMA_KEY, -1);
    AppStorage.setOrCreate(COHAVORA_TOP_INSET_VP_KEY, topInsetVp);
    AppStorage.setOrCreate(COHAVORA_BOTTOM_INSET_VP_KEY, bottomInsetVp);
    AppStorage.setOrCreate(COHAVORA_WINDOW_WIDTH_VP_KEY, 390);
    AppStorage.setOrCreate(COHAVORA_IS_EXPANDED_LAYOUT_KEY, false);
  }

  public static setWindowWidthVp(widthVp: number): void {
    const safeWidth: number = Math.max(0, widthVp);
    AppStorage.setOrCreate(COHAVORA_WINDOW_WIDTH_VP_KEY, safeWidth);
    AppStorage.setOrCreate(
      COHAVORA_IS_EXPANDED_LAYOUT_KEY,
      safeWidth >= EXPANDED_LAYOUT_BREAKPOINT_VP
    );
  }

  public static readonly VISUAL_EFFECT_MODES: Array<string> = COHAVORA_VISUAL_EFFECT_MODES;

  public static setVisualEffectMode(mode: string): void {
    AppStorage.setOrCreate(COHAVORA_EFFECT_KEY, CohavoraTheme.normalizeVisualEffectMode(mode));
    CohavoraTheme.syncEffectiveAppearanceMode();
  }

  public static normalizeVisualEffectMode(raw: string | undefined | null): string {
    const normalized: string = (raw ?? '').trim().toLowerCase();
    return COHAVORA_VISUAL_EFFECT_MODES.indexOf(normalized) >= 0 ? normalized : 'nebula';
  }

  public static visualEffectModeCode(raw: string | undefined | null): number {
    switch (CohavoraTheme.normalizeVisualEffectMode(raw)) {
      case 'off':
        return 0;
      case 'nebula':
        return 1;
      // code 2 (legacy 'moonlight') is reserved and falls back to 1
      case 'tide':
        return 3;
      case 'aurora':
        return 4;
      case 'orbit':
        return 5;
      case 'bokeh':
        return 6;
      case 'contours':
        return 7;
      case 'custom':
        return 8;
      default:
        return 1;
    }
  }

  public static setCustomThemeName(name: string): void {
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_NAME_KEY, name);
  }

  public static getCustomThemeName(): string {
    return AppStorage.get<string>(COHAVORA_CUSTOM_THEME_NAME_KEY) ?? '';
  }

  public static hasCustomThemeLoaded(): boolean {
    return AppStorage.get<boolean>(COHAVORA_CUSTOM_THEME_LOADED_KEY) ?? false;
  }

  public static setCustomThemeMeta(
    loaded: boolean,
    name: string,
    tonePolicy: number,
    bgRgb: number,
    meanLuma: number = -1
  ): void {
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_LOADED_KEY, loaded);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_NAME_KEY, loaded ? name : '');
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_TONE_POLICY_KEY, loaded ? tonePolicy : 0);
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_BG_RGB_KEY, loaded ? (bgRgb >>> 0) : 0);
    AppStorage.setOrCreate(
      COHAVORA_CUSTOM_THEME_MEAN_LUMA_KEY,
      loaded && Number.isFinite(meanLuma) ? meanLuma : -1
    );
    CohavoraTheme.syncEffectiveAppearanceMode();
  }

  public static bumpCustomThemeRevision(): void {
    const cur: number = AppStorage.get<number>(COHAVORA_CUSTOM_THEME_REV_KEY) ?? 0;
    AppStorage.setOrCreate(COHAVORA_CUSTOM_THEME_REV_KEY, cur + 1);
  }

  public static getUserAppearanceMode(): AppearanceMode {
    const raw: AppearanceMode | undefined = AppStorage.get<AppearanceMode>(COHAVORA_USER_THEME_MODE_KEY);
    if (raw !== undefined) {
      return raw;
    }
    const fallback: AppearanceMode | undefined = AppStorage.get<AppearanceMode>(COHAVORA_THEME_MODE_KEY);
    return fallback !== undefined ? fallback : AppearanceMode.TEAL;
  }

  private static appearanceToTone(mode: AppearanceMode): number {
    switch (mode) {
      case AppearanceMode.OBSIDIAN:
        return 1;
      case AppearanceMode.TEAL:
        return 2;
      default:
        return 0;
    }
  }

  private static toneToAppearance(tone: number): AppearanceMode {
    switch (tone) {
      case 1:
        return AppearanceMode.OBSIDIAN;
      case 2:
        return AppearanceMode.TEAL;
      default:
        return AppearanceMode.BUSINESS_LIGHT;
    }
  }

  public static syncEffectiveAppearanceMode(): void {
    const userMode: AppearanceMode = CohavoraTheme.getUserAppearanceMode();
    const effectMode: string = CohavoraTheme.normalizeVisualEffectMode(
      AppStorage.get<string>(COHAVORA_EFFECT_KEY)
    );
    const hasCustom: boolean = CohavoraTheme.hasCustomThemeLoaded();
    let effective: AppearanceMode = userMode;
    if (effectMode === 'custom' && hasCustom && CohavoraTheme.toneResolver !== null) {
      const policy: number = AppStorage.get<number>(COHAVORA_CUSTOM_THEME_TONE_POLICY_KEY) ?? 0;
      const bgRgb: number = (AppStorage.get<number>(COHAVORA_CUSTOM_THEME_BG_RGB_KEY) ?? 0) >>> 0;
      const meanLuma: number = AppStorage.get<number>(COHAVORA_CUSTOM_THEME_MEAN_LUMA_KEY) ?? -1;
      const resolvedTone: number = CohavoraTheme.toneResolver(
        CohavoraTheme.appearanceToTone(userMode),
        policy,
        bgRgb,
        Number.isFinite(meanLuma) ? meanLuma : -1
      );
      effective = CohavoraTheme.toneToAppearance(resolvedTone);
    }
    AppStorage.setOrCreate(COHAVORA_THEME_MODE_KEY, effective);
  }

  public static setAppearanceMode(mode: AppearanceMode): void {
    AppStorage.setOrCreate(COHAVORA_USER_THEME_MODE_KEY, mode);
    CohavoraTheme.syncEffectiveAppearanceMode();
  }

  public static getAppearanceMode(): AppearanceMode {
    const raw: AppearanceMode | undefined = AppStorage.get<AppearanceMode>(COHAVORA_THEME_MODE_KEY);
    return raw !== undefined ? raw : AppearanceMode.TEAL;
  }

  public static currentPalette(): CohavoraPalette {
    return paletteForMode(CohavoraTheme.getAppearanceMode());
  }

  public static setAvoidInsets(topVp: number, bottomVp: number): void {
    AppStorage.setOrCreate(COHAVORA_TOP_INSET_VP_KEY, Math.max(0, topVp));
    AppStorage.setOrCreate(COHAVORA_BOTTOM_INSET_VP_KEY, Math.max(0, bottomVp));
  }
}

export function argbNumberToHex(argb: number): string {
  const unsigned: number = argb >>> 0;
  return '#' + unsigned.toString(16).padStart(8, '0').toUpperCase();
}

export function scheduleGlass(p: CohavoraPalette): string {
  const rgb: number = Number.parseInt(p.accent.substring(1), 16);
  const alpha: string = p.isDark ? '8C' : (((rgb >> 8) & 255) > (rgb & 255) ? '99' : 'A6');
  return '#' + alpha + p.surface.substring(3);
}
