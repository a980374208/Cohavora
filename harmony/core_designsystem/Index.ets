// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export { EffectBackground, EffectInput, EffectScene, EffectState } from './src/main/ets/EffectBackground';
export {
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_USER_THEME_MODE_KEY,
  COHAVORA_SYSTEM_DARK_KEY,
  COHAVORA_CUSTOM_THEME_LOADED_KEY,
  COHAVORA_CUSTOM_THEME_TONE_POLICY_KEY,
  COHAVORA_CUSTOM_THEME_BG_RGB_KEY,
  COHAVORA_CUSTOM_THEME_MEAN_LUMA_KEY,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  COHAVORA_WINDOW_WIDTH_VP_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  EXPANDED_LAYOUT_BREAKPOINT_VP,
  CohavoraPalette,
  OBSIDIAN_PALETTE,
  TEAL_PALETTE,
  BUSINESS_LIGHT_PALETTE,
  paletteForMode,
  CohavoraTheme,
  argbNumberToHex,
  withHexAlpha,
  isSimpleEffectMode,
  scheduleGlass,
  cardGlass,
  cardAltGlass,
  headerGlass,
  headerGlassMid,
  topBarGradientColors,
  controlPillGlass,
  inputGlass,
  navGlassBg,
  effectiveGlassBorder,
  customThemeScrim
} from './src/main/ets/CohavoraTheme';

export { CohavoraTestTags } from './src/main/ets/CohavoraTestTags';

export {
  StatusBadgeTone,
  NavBarTabItem,
  CohavoraLogoMark,
  CohavoraCard,
  CohavoraHeroCard,
  CohavoraPrimaryButton,
  CohavoraOutlineButton,
  StatusBadgePill,
  AvatarCircle,
  CohavoraSwitchRow,
  FloatingGlassNavBar
} from './src/main/ets/CohavoraComponents';
export {
  StatusBadgePillV2,
  AvatarCircleV2
} from './src/main/ets/CohavoraComponentsV2';

export {
  VectorStrokeRenderSpec,
  vectorStrokeFromWhiteboard,
  argbIntToCssRgba,
  VectorStrokeRenderer
} from './src/main/ets/VectorStrokeRenderer';

export { ZoomableShareViewportContainer } from './src/main/ets/ZoomableShareViewportContainer';
export { DraggableFloatingContainer } from './src/main/ets/DraggableFloatingContainer';
export { CohavoraNavigationRail } from './src/main/ets/CohavoraNavigationRail';
export { CopilotMarkdownText } from './src/main/ets/CopilotMarkdownText';
export {
  CopilotPanelMessageDelegate,
  CopilotChatPanel
} from './src/main/ets/CopilotChatPanel';

export { CohavoraComboBox, CohavoraComboOptionItem } from './src/main/ets/CohavoraComboBox';
