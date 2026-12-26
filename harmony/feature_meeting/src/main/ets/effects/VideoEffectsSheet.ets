// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { fileIo as fs } from '@kit.CoreFileKit';
import { photoAccessHelper } from '@kit.MediaLibraryKit';
import {
  AppStrings,
  AppearanceMode,
  buildRepeatVirtualScrollOptions
} from 'core_model';
import {
  CohavoraPalette,
  StatusBadgePillV2,
  CohavoraComboBox,
  CohavoraComboOptionItem,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';

import {
  BUILTIN_VIDEO_EFFECT_SCHEMA_ID,
  EffectSchemaGroupUi,
  MediaEffectsUiState,
  parseEffectSchemaGroups,
  videoEffectConfigToJson
} from 'core_media';

export interface VideoEffectsVirtualBgConfig {
  mode: string;
  blurStrength: number;
  imagePath: string;
  edgeFeather: number;
}

export interface VideoEffectsSkinBeautyConfig {
  enabled: boolean;
  smooth: number;
  whiten: number;
  rosiness: number;
  sharpen: number;
  lutStrength: number;
  lutId: string;
  backlight?: number;
  underEye?: number;
  teethWhiten?: number;
  eyeBrighten?: number;
  nasolabial?: number;
}

export interface VideoEffectsFaceReshapeConfig {
  enabled: boolean;
  maxFaces: number;
  slimFace: number;
  jawSlim: number;
  chinLength: number;
  eyeEnlarge: number;
  noseSlim: number;
  mouthWidth: number;
  forehead: number;
  browLift: number;
}

export interface VideoEffectsExternalPluginState {
  activePluginId: string;
  active: boolean;
  pluginParamsJson: string;
}

export interface VideoEffectsConfigState {
  schemaVersion: number;
  virtualBackground: VideoEffectsVirtualBgConfig;
  beauty: VideoEffectsSkinBeautyConfig;
  reshape: VideoEffectsFaceReshapeConfig;
  externalPlugin: VideoEffectsExternalPluginState;
}

export interface VirtualBgPresetItem {
  id: string;
  title: string;
  kind: string;
  imagePath: string;
  pluginId: string;
  swatchStartHex: string;
  swatchEndHex: string;
  isCustom: boolean;
  available: boolean;
}

export interface VideoPluginCatalogItem {
  pluginId: string;
  version: string;
  moduleLabel: string;
  capabilitiesMask: number;
  isBuiltin: boolean;
  isSignedVerified: boolean;
  active: boolean;
  e2eeBlocked: boolean;
  supportsAudio: boolean;
  supportsVideo: boolean;
  supportsInference: boolean;
  isTrustedForE2ee: boolean;
}

export interface VideoSchemaOptionItem {
  value: string;
  label: string;
}

export interface VideoSchemaControlItem {
  key: string;
  path: string;
  type: string;
  label: string;
  currentValue: string;
  minValue: number;
  maxValue: number;
  stepValue: number;
  options: Array<VideoSchemaOptionItem>;
}

export interface VideoEffectsSheetStrings {
  title: string;
  closeBtn: string;
  resetAllBtn: string;
  tabBackground: string;
  tabBeauty: string;
  tabReshape: string;
  tabPlugins: string;
  vbgSectionTitle?: string;
  vbgPresetOff?: string;
  vbgPresetBlur?: string;
  vbgPresetStudioBlue?: string;
  vbgPresetWarmOffice?: string;
  vbgPresetMintGlass?: string;
  addCustomImageBtn: string;
  removeCustomBtn: string;
  blurStrengthLabel: string;
  edgeFeatherLabel: string;
  beautyEnableLabel: string;
  beautyResetBtn: string;
  beautySmooth: string;
  beautyWhiten: string;
  beautyRosiness: string;
  beautySharpen: string;
  beautyLutStrength: string;
  beautyLutPresetLabel?: string;
  beautyLutOriginal?: string;
  beautyLutNatural?: string;
  beautyLutClear?: string;
  beautyLutWarm?: string;
  beautyBacklight?: string;
  beautyUnderEye?: string;
  beautyFineRetouchTitle?: string;
  beautyTeethWhiten?: string;
  beautyEyeBrighten?: string;
  beautyNasolabial?: string;
  reshapeEnableLabel: string;
  reshapeResetBtn: string;
  reshapeSingleFaceHint: string;
  reshapeSlimFace: string;
  reshapeJawSlim: string;
  reshapeChinLength: string;
  reshapeEyeEnlarge: string;
  reshapeNoseSlim: string;
  reshapeMouthWidth: string;
  reshapeForehead: string;
  reshapeBrowLift: string;
  pluginsEmptyHint: string;
  e2eeActiveBanner: string;
  e2eeBlockedBannerPrefix: string;
  badgeBuiltin: string;
  badgeSigned: string;
  badgeUnsigned: string;
  badgeE2eeBlocked: string;
  badgeActive: string;
  activateBtn: string;
  deactivateBtn: string;
  inspectSchemaBtn: string;
  schemaSectionTitle: string;
  schemaEmptyHint: string;
  pickImageFailed: string;
  compareOriginalLabel?: string;
  compareOriginalActiveLabel?: string;
  compareOriginalActivePlainLabel?: string;
  aiStatusRealModelLabel?: string;
  aiStatusDownloadingLabel?: string;
  aiStatusFallbackLabel?: string;
  previewCameraOffHint?: string;
  previewEnableCameraBtn?: string;
  previewPermissionDeniedHint?: string;
  previewGrantCameraBtn?: string;
  switchCameraLabel?: string;
}

export function defaultVideoEffectsSheetStrings(
  lang: 'zh' | 'en' = AppStrings.currentLanguageCode()
): VideoEffectsSheetStrings {
  if (lang === 'en') {
    return {
      title: 'Video Effects & Plugins',
      closeBtn: 'Done',
      resetAllBtn: 'Reset All',
      tabBackground: 'Background',
      tabBeauty: 'Beauty',
      tabReshape: 'Reshape',
      tabPlugins: 'Plugins',
      vbgSectionTitle: 'Background & Presets',
      vbgPresetOff: 'Off',
      vbgPresetBlur: 'Blur',
      vbgPresetStudioBlue: 'Soft Studio',
      vbgPresetWarmOffice: 'Warm Office',
      vbgPresetMintGlass: 'Mint Glass',
      addCustomImageBtn: '+ Photo',
      removeCustomBtn: 'Remove',
      blurStrengthLabel: 'Background Blur',
      edgeFeatherLabel: 'Edge Feather',
      beautyEnableLabel: 'Skin Beauty',
      beautyResetBtn: 'Reset Beauty',
      beautySmooth: 'Skin Smooth',
      beautyWhiten: 'Brighten / Whiten',
      beautyRosiness: 'Rosiness',
      beautySharpen: 'Clarity Sharpen',
      beautyLutStrength: 'Color Filter (LUT)',
      beautyLutPresetLabel: 'Filter Preset',
      beautyLutOriginal: 'Original',
      beautyLutNatural: 'Natural',
      beautyLutClear: 'Clear',
      beautyLutWarm: 'Warm',
      beautyBacklight: 'Backlight',
      beautyUnderEye: 'Under-Eye',
      beautyFineRetouchTitle: 'Fine Retouch',
      beautyTeethWhiten: 'Teeth Whiten',
      beautyEyeBrighten: 'Eye Brighten',
      beautyNasolabial: 'Nasolabial',
      reshapeEnableLabel: 'Facial Reshape (8-Dim)',
      reshapeResetBtn: 'Reset Reshape',
      reshapeSingleFaceHint: 'Primary speaker single-face lock (max_faces = 1)',
      reshapeSlimFace: 'Face Slim',
      reshapeJawSlim: 'V-Face Jaw',
      reshapeChinLength: 'Chin Length',
      reshapeEyeEnlarge: 'Eye Enlarge',
      reshapeNoseSlim: 'Nose Slim',
      reshapeMouthWidth: 'Mouth Shape',
      reshapeForehead: 'Forehead',
      reshapeBrowLift: 'Brow Lift',
      pluginsEmptyHint: 'No external video plugins loaded. Built-in pipeline active.',
      e2eeActiveBanner: 'E2EE Required: unsigned external plugins are blocked automatically.',
      e2eeBlockedBannerPrefix: 'Blocked in E2EE room: ',
      badgeBuiltin: 'Built-in',
      badgeSigned: 'Ed25519 Signed',
      badgeUnsigned: 'Unsigned',
      badgeE2eeBlocked: 'E2EE Blocked',
      badgeActive: 'Active',
      activateBtn: 'Enable',
      deactivateBtn: 'Disable',
      inspectSchemaBtn: 'Params',
      schemaSectionTitle: 'Dynamic Schema Controls',
      schemaEmptyHint: 'Select a plugin or tap Params to inspect schema properties.',
      pickImageFailed: 'Unable to import selected background image',
      compareOriginalLabel: 'Hold to Compare',
      compareOriginalActiveLabel: 'Original preview (background kept)',
      compareOriginalActivePlainLabel: 'Original preview',
      aiStatusRealModelLabel: 'AI Engine Ready',
      aiStatusDownloadingLabel: 'Downloading models…',
      aiStatusFallbackLabel: 'Basic mode (Tap to download)',
      previewCameraOffHint: 'Camera is off',
      previewEnableCameraBtn: 'Enable Camera Preview',
      previewPermissionDeniedHint: 'Camera permission is needed for live effect preview',
      previewGrantCameraBtn: 'Grant & Preview',
      switchCameraLabel: 'Switch Camera'
    };
  }
  return {
    title: '视频特效与动态插件',
    closeBtn: '完成',
    resetAllBtn: '全部重置',
    tabBackground: '虚拟背景',
    tabBeauty: '肤质美颜',
    tabReshape: '五官微调',
    tabPlugins: '插件列表',
    vbgSectionTitle: '背景模式与预设',
    vbgPresetOff: '关闭',
    vbgPresetBlur: '背景虚化',
    vbgPresetStudioBlue: '柔光影棚',
    vbgPresetWarmOffice: '暖色办公',
    vbgPresetMintGlass: '薄荷玻璃',
    addCustomImageBtn: '+ 自定义图',
    removeCustomBtn: '移除',
    blurStrengthLabel: '背景虚化强度',
    edgeFeatherLabel: '边缘引导羽化',
    beautyEnableLabel: '启用肤质美颜',
    beautyResetBtn: '重置美颜',
    beautySmooth: '精细磨皮',
    beautyWhiten: '自然美白',
    beautyRosiness: '气色红润',
    beautySharpen: '清晰锐化',
    beautyLutStrength: '滤镜调色 (LUT)',
    beautyLutPresetLabel: '滤镜预设',
    beautyLutOriginal: '原色',
    beautyLutNatural: '自然',
    beautyLutClear: '清透',
    beautyLutWarm: '暖阳',
    beautyBacklight: '逆光补偿',
    beautyUnderEye: '眼下淡化',
    beautyFineRetouchTitle: '细节微美妆',
    beautyTeethWhiten: '白牙',
    beautyEyeBrighten: '亮眼',
    beautyNasolabial: '法令纹淡化',
    reshapeEnableLabel: '启用五官微调（8 维）',
    reshapeResetBtn: '重置微调',
    reshapeSingleFaceHint: '主讲人单脸锁定防路人误形变（max_faces = 1）',
    reshapeSlimFace: '瘦脸',
    reshapeJawSlim: 'V 脸窄颌',
    reshapeChinLength: '下巴调节',
    reshapeEyeEnlarge: '自然大眼',
    reshapeNoseSlim: '鼻翼收窄',
    reshapeMouthWidth: '唇形微调',
    reshapeForehead: '额头高度',
    reshapeBrowLift: '眉眼提升',
    pluginsEmptyHint: '暂无外部视频插件，当前运行内置开源零拷贝特效管线。',
    e2eeActiveBanner: '当前为强制 E2EE 会议，未签名外部插件已自动阻断。',
    e2eeBlockedBannerPrefix: '强制 E2EE 会议已拦截未签名插件：',
    badgeBuiltin: '内置',
    badgeSigned: 'Ed25519 已签名',
    badgeUnsigned: '未签名',
    badgeE2eeBlocked: 'E2EE 已阻断',
    badgeActive: '已启用',
    activateBtn: '启用',
    deactivateBtn: '停用',
    inspectSchemaBtn: '参数',
    schemaSectionTitle: '动态 Schema 参数面板',
    schemaEmptyHint: '点击插件右侧“参数”查看或调整声明式属性。',
    pickImageFailed: '导入自定义背景图失败',
    compareOriginalLabel: '长按对比原图',
    compareOriginalActiveLabel: '正在对比原图（背景保护保持开启）',
    compareOriginalActivePlainLabel: '正在对比原图',
    aiStatusRealModelLabel: 'AI 引擎就绪',
    aiStatusDownloadingLabel: '模型下载中…',
    aiStatusFallbackLabel: '基础模式（点击下载模型）',
    previewCameraOffHint: '摄像头未开启',
    previewEnableCameraBtn: '开启摄像头以预览',
    previewPermissionDeniedHint: '需要摄像头权限以实时预览特效',
    previewGrantCameraBtn: '授权并开启预览',
    switchCameraLabel: '切换摄像头'
  };
}

export function createPlaceholderVirtualBgPreset(): VirtualBgPresetItem {
  return {
    id: 'vb:off',
    title: 'Off',
    kind: 'off',
    imagePath: '',
    pluginId: '',
    swatchStartHex: '#FF1E2634',
    swatchEndHex: '#FF283447',
    isCustom: false,
    available: true
  };
}

export function createPlaceholderVideoPlugin(): VideoPluginCatalogItem {
  return {
    pluginId: '',
    version: '1.0.0',
    moduleLabel: '',
    capabilitiesMask: 0,
    isBuiltin: true,
    isSignedVerified: true,
    active: false,
    e2eeBlocked: false,
    supportsAudio: false,
    supportsVideo: true,
    supportsInference: false,
    isTrustedForE2ee: true
  };
}

function schemaControlValue(parsed: Object | null, path: string, defaultValue: string): string {
  const segments: Array<string> = path.split('.');
  let cursor: Object | null = parsed;
  for (let i: number = 0; i < segments.length; i++) {
    if (cursor === null || typeof cursor !== 'object' || Array.isArray(cursor)) {
      return defaultValue;
    }
    const rec: Record<string, Object> = cursor as Record<string, Object>;
    const nextVal: Object | undefined = rec[segments[i]];
    if (nextVal === undefined) {
      return defaultValue;
    }
    cursor = nextVal;
  }
  return cursor !== null && typeof cursor !== 'object' ? String(cursor) : defaultValue;
}

export function buildVideoSchemaControls(state: MediaEffectsUiState): Array<VideoSchemaControlItem> {
  const schemaGroups: Array<EffectSchemaGroupUi> = parseEffectSchemaGroups(state.selectedSchemaJson);
  const controls: Array<VideoSchemaControlItem> = [];
  if (!schemaGroups.some((group: EffectSchemaGroupUi) => group.properties.length > 0)) {
    return controls;
  }
  const plugin: string = state.selectedSchemaPluginId.trim();
  const raw: string = plugin.length === 0 || plugin === BUILTIN_VIDEO_EFFECT_SCHEMA_ID
    ? videoEffectConfigToJson(state.videoConfig)
    : state.videoConfig.externalPlugin.pluginParamsJson;
  let parsed: Object | null = null;
  if (raw.trim().length > 0) {
    try {
      parsed = JSON.parse(raw) as Object | null;
    } catch (_) {
      // Invalid plugin settings leave every control at its schema default.
    }
  }
  for (let g: number = 0; g < schemaGroups.length; g++) {
    const grp: EffectSchemaGroupUi = schemaGroups[g];
    for (let p: number = 0; p < grp.properties.length; p++) {
      const prop = grp.properties[p];
      const opts: Array<VideoSchemaOptionItem> = [];
      for (let o: number = 0; o < prop.options.length; o++) {
        opts.push({ value: prop.options[o].value, label: prop.options[o].label });
      }
      controls.push({
        key: prop.key,
        path: prop.path,
        type: prop.type,
        label: prop.label,
        currentValue: schemaControlValue(parsed, prop.path, prop.defaultValue),
        minValue: prop.minValue,
        maxValue: prop.maxValue,
        stepValue: prop.stepValue,
        options: opts
      });
    }
  }
  return controls;
}

export function createPlaceholderSchemaControl(): VideoSchemaControlItem {
  return {
    key: '',
    path: '',
    type: 'float',
    label: '',
    currentValue: '0',
    minValue: 0,
    maxValue: 1,
    stepValue: 0.05,
    options: []
  };
}

export function createDefaultVideoEffectsConfigState(): VideoEffectsConfigState {
  return {
    schemaVersion: 1,
    virtualBackground: {
      mode: 'off',
      blurStrength: 0.65,
      imagePath: '',
      edgeFeather: 0.50
    },
    beauty: {
      enabled: false,
      smooth: 0.0,
      whiten: 0.0,
      rosiness: 0.0,
      sharpen: 0.0,
      lutStrength: 0.0,
      lutId: '',
      backlight: 0.0,
      underEye: 0.0,
      teethWhiten: 0.0,
      eyeBrighten: 0.0,
      nasolabial: 0.0
    },
    reshape: {
      enabled: false,
      maxFaces: 1,
      slimFace: 0.0,
      jawSlim: 0.0,
      chinLength: 0.0,
      eyeEnlarge: 0.0,
      noseSlim: 0.0,
      mouthWidth: 0.0,
      forehead: 0.0,
      browLift: 0.0
    },
    externalPlugin: {
      activePluginId: '',
      active: false,
      pluginParamsJson: '{}'
    }
  };
}

function cloneVideoEffectsConfigState(src: VideoEffectsConfigState): VideoEffectsConfigState {
  return {
    schemaVersion: src.schemaVersion,
    virtualBackground: {
      mode: src.virtualBackground.mode,
      blurStrength: src.virtualBackground.blurStrength,
      imagePath: src.virtualBackground.imagePath,
      edgeFeather: src.virtualBackground.edgeFeather
    },
    beauty: {
      enabled: src.beauty.enabled,
      smooth: src.beauty.smooth,
      whiten: src.beauty.whiten,
      rosiness: src.beauty.rosiness,
      sharpen: src.beauty.sharpen,
      lutStrength: src.beauty.lutStrength,
      lutId: src.beauty.lutId,
      backlight: src.beauty.backlight ?? 0.0,
      underEye: src.beauty.underEye ?? 0.0,
      teethWhiten: src.beauty.teethWhiten ?? 0.0,
      eyeBrighten: src.beauty.eyeBrighten ?? 0.0,
      nasolabial: src.beauty.nasolabial ?? 0.0
    },
    reshape: {
      enabled: src.reshape.enabled,
      maxFaces: src.reshape.maxFaces,
      slimFace: src.reshape.slimFace,
      jawSlim: src.reshape.jawSlim,
      chinLength: src.reshape.chinLength,
      eyeEnlarge: src.reshape.eyeEnlarge,
      noseSlim: src.reshape.noseSlim,
      mouthWidth: src.reshape.mouthWidth,
      forehead: src.reshape.forehead,
      browLift: src.reshape.browLift
    },
    externalPlugin: {
      activePluginId: src.externalPlugin.activePluginId,
      active: src.externalPlugin.active,
      pluginParamsJson: src.externalPlugin.pluginParamsJson
    }
  };
}

/**
 * MVD row/tile delegate for virtual background presets inside horizontal List + Repeat.
 */
@ReusableV2
@ComponentV2
export struct VirtualBgPresetDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: VirtualBgPresetItem = createPlaceholderVirtualBgPreset();
  @Param displayTitle: string = '';
  @Param selected: boolean = false;
  @Param removeLabel: string = 'Remove';

  @Event onSelectPreset: (preset: VirtualBgPresetItem) => void = (_p: VirtualBgPresetItem) => {};
  @Event onRemoveCustom: (presetId: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column({ space: 6 }) {
      Stack({ alignContent: Alignment.TopEnd }) {
        Column()
          .width(76)
          .height(56)
          .borderRadius(12)
          .linearGradient({
            angle: 135,
            colors: [
              [this.item.swatchStartHex, 0.0],
              [this.item.swatchEndHex, 1.0]
            ]
          })
          .border({
            width: this.selected ? 2 : 1,
            color: this.selected ? this.palette().accent : this.palette().border
          })
          .opacity(this.item.available ? 1.0 : 0.45)

        if (this.item.isCustom) {
          Text('✕')
            .fontSize(10)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#99000000')
            .padding({ left: 5, right: 5, top: 2, bottom: 2 })
            .borderRadius(999)
            .margin(4)
            .onClick(() => {
              this.onRemoveCustom(this.item.id);
            })
        }
      }
      .width(76)
      .height(56)

      Text(this.displayTitle.length > 0 ? this.displayTitle : this.item.title)
        .fontSize(11.5)
        .fontWeight(this.selected ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(this.selected ? this.palette().accent : this.palette().text)
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
        .width(76)
        .textAlign(TextAlign.Center)
    }
    .alignItems(HorizontalAlign.Center)
    .onClick(() => {
      if (this.item.available) {
        this.onSelectPreset(this.item);
      }
    })
  }
}

/**
 * MVD row delegate for plugin catalog items with E2EE trust/block badges.
 */
@ReusableV2
@ComponentV2
export struct VideoPluginCatalogDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: VideoPluginCatalogItem = createPlaceholderVideoPlugin();
  @Param strings: VideoEffectsSheetStrings = defaultVideoEffectsSheetStrings();

  @Event onToggleActive: (pluginId: string, active: boolean) => void =
    (_pid: string, _act: boolean) => {};
  @Event onInspectSchema: (pluginId: string) => void = (_pid: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private displayTitle(): string {
    return this.item.moduleLabel.trim().length > 0
      ? this.item.moduleLabel
      : this.item.pluginId;
  }

  build() {
    Column({ space: 8 }) {
      Row({ space: 8 }) {
        Column({ space: 3 }) {
          Text(this.displayTitle())
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.active ? this.palette().accent : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
          Text(`${this.item.pluginId} · v${this.item.version}`)
            .fontSize(11)
            .fontColor(this.palette().textMuted)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        if (this.item.active) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.badgeActive,
            tone: StatusBadgeTone.SUCCESS
          })
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Row({ space: 6 }) {
        if (this.item.isBuiltin) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.badgeBuiltin,
            tone: StatusBadgeTone.ACCENT
          })
        } else if (this.item.isSignedVerified) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.badgeSigned,
            tone: StatusBadgeTone.SUCCESS
          })
        } else {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.badgeUnsigned,
            tone: StatusBadgeTone.WARNING
          })
        }

        if (this.item.e2eeBlocked) {
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.strings.badgeE2eeBlocked,
            tone: StatusBadgeTone.DANGER
          })
        }

        Blank()

        Button(this.strings.inspectSchemaBtn)
          .height(28)
          .fontSize(11)
          .fontColor(this.palette().text)
          .backgroundColor(this.palette().surface)
          .border({ width: 1, color: this.palette().border })
          .borderRadius(8)
          .padding({ left: 10, right: 10 })
          .onClick(() => {
            this.onInspectSchema(this.item.pluginId);
          })

        Button(this.item.active ? this.strings.deactivateBtn : this.strings.activateBtn)
          .height(28)
          .fontSize(11)
          .fontColor(this.item.active ? this.palette().danger : this.palette().onAccent)
          .backgroundColor(this.item.active ? this.palette().dangerSoft : this.palette().accent)
          .borderRadius(8)
          .padding({ left: 10, right: 10 })
          .enabled(!this.item.e2eeBlocked)
          .opacity(this.item.e2eeBlocked ? 0.45 : 1.0)
          .onClick(() => {
            this.onToggleActive(this.item.pluginId, !this.item.active);
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(this.item.active ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.e2eeBlocked
        ? this.palette().danger
        : (this.item.active ? this.palette().accent : this.palette().border)
    })
  }
}

/**
 * MVD row delegate for dynamic OBS-style JSON Schema properties.
 */
@ReusableV2
@ComponentV2
export struct SchemaControlRowDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param control: VideoSchemaControlItem = createPlaceholderSchemaControl();

  @Event onUpdateValue: (path: string, rawValue: string) => void =
    (_path: string, _val: string) => {};
  @Event onDragStateChange: (dragging: boolean) => void = (_d: boolean) => {};

  private isDragging: boolean = false;

  aboutToDisappear(): void {
    if (this.isDragging) {
      this.isDragging = false;
      this.onDragStateChange(false);
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private parsedNum(): number {
    const n: number = Number(this.control.currentValue);
    if (!Number.isFinite(n)) {
      return this.control.minValue;
    }
    return Math.min(this.control.maxValue, Math.max(this.control.minValue, n));
  }

  private parsedBool(): boolean {
    const s: string = this.control.currentValue.trim().toLowerCase();
    return s === 'true' || s === '1';
  }

  build() {
    Column({ space: 6 }) {
      if (this.control.type === 'bool') {
        Row({ space: 8 }) {
          Text(this.control.label)
            .fontSize(12.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .layoutWeight(1)
          Toggle({ type: ToggleType.Switch, isOn: this.parsedBool() })
            .selectedColor(this.palette().accent)
            .onChange((isOn: boolean) => {
              this.onUpdateValue(this.control.path, isOn ? 'true' : 'false');
            })
        }
        .width('100%')
      } else if (this.control.type === 'float' || this.control.type === 'int') {
        Row() {
          Text(this.control.label)
            .fontSize(12.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .layoutWeight(1)
          Text(
            this.control.type === 'int'
              ? String(Math.round(this.parsedNum()))
              : this.parsedNum().toFixed(2)
          )
            .fontSize(11.5)
            .fontColor(this.palette().accent)
        }
        .width('100%')

        Slider({
          value: this.parsedNum(),
          min: this.control.minValue,
          max: this.control.maxValue > this.control.minValue ? this.control.maxValue : this.control.minValue + 1,
          step: this.control.stepValue > 0 ? this.control.stepValue : 0.05,
          style: SliderStyle.OutSet
        })
          .trackThickness(3.5)
          .blockSize({ width: 16, height: 16 })
          .blockColor(this.palette().surface)
          .blockBorderColor(this.palette().accent)
          .blockBorderWidth(2.5)
          .trackBorderRadius(2)
          .selectedBorderRadius(2)
          .trackColor(this.palette().border)
          .selectedColor(this.palette().accent)
          .height(26)
          .onChange((val: number, mode: SliderChangeMode) => {
            if (mode === SliderChangeMode.Begin || mode === SliderChangeMode.Moving) {
              if (!this.isDragging) {
                this.isDragging = true;
                this.onDragStateChange(true);
              }
            } else if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click) {
              if (this.isDragging) {
                this.isDragging = false;
                this.onDragStateChange(false);
              }
            }
            if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click || mode === SliderChangeMode.Moving) {
              const outStr: string = this.control.type === 'int'
                ? String(Math.round(val))
                : val.toFixed(2);
              this.onUpdateValue(this.control.path, outStr);
            }
          })
      } else if (this.control.type === 'enum' && this.control.options.length > 0) {
        Text(this.control.label)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().text)
          .width('100%')
        if (this.control.options.length >= 3) {
          CohavoraComboBox({
            themeMode: this.themeMode,
            selectedTitle: this.control.options.find((option: VideoSchemaOptionItem): boolean =>
              option.value === this.control.currentValue)?.label ?? this.control.currentValue,
            items: this.control.options.map((option: VideoSchemaOptionItem): CohavoraComboOptionItem => ({
              id: option.value,
              title: option.label,
              subtitle: '',
              selected: option.value === this.control.currentValue,
              badgeText: '',
              badgeTone: StatusBadgeTone.NEUTRAL
            })),
            onChoose: (value: string) => { this.onUpdateValue(this.control.path, value); }
          })
        } else {
          List({ space: 6 }) {
            Repeat<VideoSchemaOptionItem>(this.control.options)
              .each((ri: RepeatItem<VideoSchemaOptionItem>) => {
                ListItem() {
                  Button(ri.item.label)
                    .height(28)
                    .fontSize(11)
                    .fontColor(
                      this.control.currentValue === ri.item.value
                        ? this.palette().onAccent
                        : this.palette().text
                    )
                    .backgroundColor(
                      this.control.currentValue === ri.item.value
                        ? this.palette().accent
                        : this.palette().surface
                    )
                    .border({ width: 1, color: this.palette().border })
                    .borderRadius(8)
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.onUpdateValue(this.control.path, ri.item.value);
                    })
                }
              })
              .key((opt: VideoSchemaOptionItem) => `${opt.value}_${this.control.currentValue === opt.value ? 1 : 0}`)
              .virtualScroll(buildRepeatVirtualScrollOptions(this.control.options.length, false))
          }
          .listDirection(Axis.Horizontal)
          .width('100%')
          .height(34)
          .scrollBar(BarState.Off)
        }
      } else {
        Text(this.control.label)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().text)
          .width('100%')
        TextInput({ text: this.control.currentValue })
          .height(34)
          .fontSize(12)
          .fontColor(this.palette().text)
          .backgroundColor(this.palette().surface)
          .borderRadius(8)
          .onSubmit((_enterKey: EnterKeyType, event: SubmitEvent) => {
            this.onUpdateValue(this.control.path, event.text);
          })
      }
    }
    .width('100%')
    .padding(10)
    .borderRadius(12)
    .backgroundColor(this.palette().surfaceAlt)
    .border({ width: 1, color: this.palette().border })
  }
}

@ComponentV2
struct EffectSliderRowV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param label: string = '';
  @Param value: number = 0;
  @Param minVal: number = 0;
  @Param maxVal: number = 1;
  @Param stepVal: number = 0.05;
  @Param enabledState: boolean = true;

  @Event onValueChange: (val: number) => void = (_v: number) => {};
  @Event onDragStateChange: (dragging: boolean) => void = (_d: boolean) => {};

  private isDragging: boolean = false;

  aboutToDisappear(): void {
    if (this.isDragging) {
      this.isDragging = false;
      this.onDragStateChange(false);
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private displayPercent(): string {
    const pct: number = Math.round(this.value * 100);
    if (this.minVal < 0 && pct > 0) {
      return `+${pct}%`;
    }
    return `${pct}%`;
  }

  build() {
    Column({ space: 4 }) {
      Row() {
        Text(this.label)
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().text)
          .layoutWeight(1)
        Text(this.displayPercent())
          .fontSize(11.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().accent)
      }
      .width('100%')

      Slider({
        value: this.value,
        min: this.minVal,
        max: this.maxVal,
        step: this.stepVal,
        style: SliderStyle.OutSet
      })
        .trackThickness(3.5)
        .blockSize({ width: 16, height: 16 })
        .blockColor(this.palette().surface)
        .blockBorderColor(this.palette().accent)
        .blockBorderWidth(2.5)
        .trackBorderRadius(2)
        .selectedBorderRadius(2)
        .trackColor(this.palette().border)
        .selectedColor(this.palette().accent)
        .height(26)
        .enabled(this.enabledState)
        .opacity(this.enabledState ? 1.0 : 0.45)
        .onChange((val: number, mode: SliderChangeMode) => {
          if (mode === SliderChangeMode.Begin || mode === SliderChangeMode.Moving) {
            if (!this.isDragging) {
              this.isDragging = true;
              this.onDragStateChange(true);
            }
          } else if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click) {
            if (this.isDragging) {
              this.isDragging = false;
              this.onDragStateChange(false);
            }
          }
          if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click || mode === SliderChangeMode.Moving) {
            this.onValueChange(Number(val.toFixed(2)));
          }
        })
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 8, bottom: 6 })
    .borderRadius(12)
    .backgroundColor(this.palette().surfaceAlt)
  }
}

/**
 * In-meeting Video Effects bottom sheet (@ComponentV2 + MVD virtualized Repeat lists).
 * Supports Virtual Background presets + custom PhotoViewPicker, Skin Beauty, 8-dim Facial Reshape,
 * Plugin Catalog with E2EE trust badges, and dynamic OBS-style JSON Schema controls.
 */
@ComponentV2
export struct VideoEffectsSheet {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param config: VideoEffectsConfigState = createDefaultVideoEffectsConfigState();
  @Param virtualBgPresets: Array<VirtualBgPresetItem> = [];
  @Param pluginCatalog: Array<VideoPluginCatalogItem> = [];
  @Param schemaControls: Array<VideoSchemaControlItem> = [];
  @Param e2eeRequired: boolean = false;
  @Param e2eeBlockedPluginId: string = '';
  @Param statusMessage: string = '';
  @Param strings: VideoEffectsSheetStrings = defaultVideoEffectsSheetStrings();
  @Param initialTabIndex: number = 0;
  @Param bottomSafeInsetVp: number = 0;
  @Param transparentSurface: boolean = false;

  @Event onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => void =
    (_p: VirtualBgPresetItem) => {};
  @Event onAddCustomVirtualBg: (sandboxPath: string, title: string) => void =
    (_path: string, _title: string) => {};
  @Event onRemoveCustomVirtualBg: (presetId: string) => void = (_id: string) => {};
  @Event onUpdateConfig: (nextConfig: VideoEffectsConfigState) => void =
    (_cfg: VideoEffectsConfigState) => {};
  @Event onResetBeauty: () => void = () => {};
  @Event onResetReshape: () => void = () => {};
  @Event onResetAll: () => void = () => {};
  @Event onSetPluginActive: (pluginId: string, active: boolean) => void =
    (_pid: string, _act: boolean) => {};
  @Event onInspectPluginSchema: (pluginId: string) => void = (_pid: string) => {};
  @Event onUpdateSchemaValue: (path: string, rawValue: string) => void =
    (_path: string, _val: string) => {};
  @Event onSliderDragChanged: (dragging: boolean) => void = (_d: boolean) => {};
  @Event onClose: () => void = () => {};

  @Local private activeTab: number = 0; // 0=Bg, 1=Beauty, 2=Reshape, 3=Plugins
  @Local private localNotice: string = '';
  @Local private fineRetouchExpanded: boolean = false;
  private draggingSliderCount: number = 0;

  aboutToAppear(): void {
    const safeTab: number = Math.max(0, Math.min(3, Math.floor(this.initialTabIndex)));
    this.activeTab = safeTab;
  }

  aboutToDisappear(): void {
    if (this.draggingSliderCount > 0) {
      this.draggingSliderCount = 0;
      this.onSliderDragChanged(false);
    }
  }

  private handleChildSliderDrag(dragging: boolean): void {
    if (dragging) {
      this.draggingSliderCount += 1;
      if (this.draggingSliderCount === 1) {
        this.onSliderDragChanged(true);
      }
    } else if (this.draggingSliderCount > 0) {
      this.draggingSliderCount -= 1;
      if (this.draggingSliderCount === 0) {
        this.onSliderDragChanged(false);
      }
    }
  }

  private resetSliderDragState(): void {
    if (this.draggingSliderCount > 0) {
      this.draggingSliderCount = 0;
      this.onSliderDragChanged(false);
    }
  }

  private lutPresetLabelText(): string {
    return this.strings.beautyLutPresetLabel ?? AppStrings.get('effects_beauty_lut_preset');
  }

  private vbgSectionTitleText(): string {
    return this.strings.vbgSectionTitle ?? AppStrings.get('effects_vbg_section_title');
  }

  private resolvePresetDisplayTitle(item: VirtualBgPresetItem): string {
    if (item.id === 'vb:off' || item.kind === 'off') {
      return this.strings.vbgPresetOff ?? AppStrings.get('effects_vbg_preset_off');
    }
    if (item.id === 'vb:blur' || item.kind === 'blur') {
      return this.strings.vbgPresetBlur ?? AppStrings.get('effects_vbg_preset_blur');
    }
    if (item.id === 'preset:studio_blue') {
      return this.strings.vbgPresetStudioBlue ?? AppStrings.get('effects_vbg_preset_studio_blue');
    }
    if (item.id === 'preset:warm_office') {
      return this.strings.vbgPresetWarmOffice ?? AppStrings.get('effects_vbg_preset_warm_office');
    }
    if (item.id === 'preset:mint_glass') {
      return this.strings.vbgPresetMintGlass ?? AppStrings.get('effects_vbg_preset_mint_glass');
    }
    return item.title;
  }

  private lutOptionTitle(presetId: string): string {
    if (presetId === 'natural') {
      return this.strings.beautyLutNatural ?? AppStrings.get('effects_beauty_lut_natural');
    }
    if (presetId === 'clear') {
      return this.strings.beautyLutClear ?? AppStrings.get('effects_beauty_lut_clear');
    }
    if (presetId === 'warm') {
      return this.strings.beautyLutWarm ?? AppStrings.get('effects_beauty_lut_warm');
    }
    return this.strings.beautyLutOriginal ?? AppStrings.get('effects_beauty_lut_original');
  }

  private buildLutComboItems(): Array<CohavoraComboOptionItem> {
    const cur: string = this.config.beauty.lutId.trim();
    const ids: Array<string> = ['', 'natural', 'clear', 'warm'];
    const out: Array<CohavoraComboOptionItem> = [];
    for (let i: number = 0; i < ids.length; i++) {
      const id: string = ids[i];
      const isSel: boolean = (id === '' && cur !== 'natural' && cur !== 'clear' && cur !== 'warm') || cur === id;
      out.push({
        id: id,
        title: this.lutOptionTitle(id),
        subtitle: '',
        selected: isSel,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL
      });
    }
    return out;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private isPresetSelected(preset: VirtualBgPresetItem): boolean {
    if (preset.kind === 'off') {
      return this.config.virtualBackground.mode === 'off';
    }
    if (preset.kind === 'blur') {
      return this.config.virtualBackground.mode === 'blur';
    }
    if (preset.kind === 'image') {
      return (
        this.config.virtualBackground.mode === 'image' &&
        this.config.virtualBackground.imagePath === preset.imagePath
      );
    }
    if (preset.kind === 'plugin') {
      return (
        this.config.virtualBackground.mode === 'plugin' &&
        this.config.externalPlugin.active &&
        this.config.externalPlugin.activePluginId === preset.pluginId
      );
    }
    return false;
  }

  private async pickCustomBackgroundImage(): Promise<void> {
    this.localNotice = '';
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const photoPicker: photoAccessHelper.PhotoViewPicker = new photoAccessHelper.PhotoViewPicker();
      const opts: photoAccessHelper.PhotoSelectOptions = new photoAccessHelper.PhotoSelectOptions();
      opts.MIMEType = photoAccessHelper.PhotoViewMIMETypes.IMAGE_TYPE;
      opts.maxSelectNumber = 1;
      const res: photoAccessHelper.PhotoSelectResult = await photoPicker.select(opts);
      if (res.photoUris.length === 0 || res.photoUris[0].length === 0) {
        return;
      }
      const uri: string = res.photoUris[0];
      const bgDir: string = `${ctx.filesDir}/virtual_bg`;
      try {
        if (!fs.accessSync(bgDir)) {
          fs.mkdirSync(bgDir, true);
        }
      } catch (_) {
        try {
          fs.mkdirSync(bgDir, true);
        } catch (_) {
        }
      }
      const parts: Array<string> = uri.split('/');
      const rawName: string = parts.length > 0 ? parts[parts.length - 1] : `bg_${Date.now()}.jpg`;
      const sanitizedName: string = rawName.replace(/[^A-Za-z0-9._-]/g, '_');
      const targetPath: string = `${bgDir}/${Date.now()}_${sanitizedName}`;
      const srcFile: fs.File = await fs.open(uri, fs.OpenMode.READ_ONLY);
      try {
        await fs.copyFile(srcFile.fd, targetPath);
      } finally {
        await fs.close(srcFile);
      }
      this.onAddCustomVirtualBg(targetPath, sanitizedName);
    } catch (_) {
      this.localNotice = this.strings.pickImageFailed;
    }
  }

  private updateBeautyField(apply: (next: VideoEffectsConfigState) => void): void {
    const next: VideoEffectsConfigState = cloneVideoEffectsConfigState(this.config);
    apply(next);
    this.onUpdateConfig(next);
  }

  @Builder
  private renderTabPill(idx: number, label: string) {
    Button(label)
      .height(32)
      .layoutWeight(1)
      .fontSize(12)
      .fontWeight(this.activeTab === idx ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(this.activeTab === idx ? this.palette().onAccent : this.palette().textSub)
      .backgroundColor(this.activeTab === idx ? this.palette().accent : this.palette().surfaceAlt)
      .borderRadius(10)
      .padding({ left: 6, right: 6 })
      .onClick(() => {
        this.resetSliderDragState();
        this.activeTab = idx;
      })
  }

  build() {
    Column({ space: 12 }) {
      Row({ space: 8 }) {
        Text(this.strings.title)
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        Button(this.strings.resetAllBtn)
          .height(30)
          .fontSize(11.5)
          .fontColor(this.palette().danger)
          .backgroundColor(this.palette().dangerSoft)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .onClick(() => {
            this.onResetAll();
          })

        Button(this.strings.closeBtn)
          .height(30)
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().onAccent)
          .backgroundColor(this.palette().accent)
          .borderRadius(999)
          .padding({ left: 12, right: 12 })
          .onClick(() => {
            this.onClose();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.e2eeBlockedPluginId.length > 0) {
        Text(`${this.strings.e2eeBlockedBannerPrefix}${this.e2eeBlockedPluginId}`)
          .fontSize(11.5)
          .fontColor(this.palette().danger)
          .backgroundColor(this.palette().dangerSoft)
          .padding({ left: 10, right: 10, top: 6, bottom: 6 })
          .borderRadius(10)
          .width('100%')
      } else if (this.e2eeRequired) {
        Text(this.strings.e2eeActiveBanner)
          .fontSize(11.5)
          .fontColor(this.palette().warning)
          .backgroundColor(this.palette().warningSoft)
          .padding({ left: 10, right: 10, top: 6, bottom: 6 })
          .borderRadius(10)
          .width('100%')
      }

      if (this.localNotice.length > 0 || this.statusMessage.length > 0) {
        Text(this.localNotice.length > 0 ? this.localNotice : this.statusMessage)
          .fontSize(11.5)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surfaceAlt)
          .padding({ left: 10, right: 10, top: 6, bottom: 6 })
          .borderRadius(10)
          .width('100%')
      }

      Row({ space: 6 }) {
        this.renderTabPill(0, this.strings.tabBackground)
        this.renderTabPill(1, this.strings.tabBeauty)
        this.renderTabPill(2, this.strings.tabReshape)
        this.renderTabPill(3, this.strings.tabPlugins)
      }
      .width('100%')

      if (this.activeTab === 0) {
        Scroll() {
          Column({ space: 12 }) {
          Row({ space: 8 }) {
            Text(this.vbgSectionTitleText())
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().text)
              .layoutWeight(1)

            Button(this.strings.addCustomImageBtn)
              .height(30)
              .fontSize(11.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .border({ width: 1, color: this.palette().accent })
              .borderRadius(999)
              .padding({ left: 12, right: 12 })
              .onClick(() => {
                this.pickCustomBackgroundImage().catch(() => {});
              })
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          List({ space: 10 }) {
            Repeat<VirtualBgPresetItem>(this.virtualBgPresets)
              .each((ri: RepeatItem<VirtualBgPresetItem>) => {
                ListItem() {
                  VirtualBgPresetDelegate({
                    themeMode: this.themeMode,
                    item: ri.item,
                    displayTitle: this.resolvePresetDisplayTitle(ri.item),
                    selected: this.isPresetSelected(ri.item),
                    removeLabel: this.strings.removeCustomBtn,
                    onSelectPreset: (p: VirtualBgPresetItem) => {
                      this.onSelectVirtualBgPreset(p);
                    },
                    onRemoveCustom: (id: string) => {
                      this.onRemoveCustomVirtualBg(id);
                    }
                  })
                }
              })
              .key((item: VirtualBgPresetItem) =>
                `${item.id}_${this.resolvePresetDisplayTitle(item)}_${this.isPresetSelected(item) ? 1 : 0}_${item.available ? 1 : 0}`
              )
              .virtualScroll(buildRepeatVirtualScrollOptions(this.virtualBgPresets.length, true))
          }
          .listDirection(Axis.Horizontal)
          .width('100%')
          .height(82)
          .scrollBar(BarState.Off)

          if (this.config.virtualBackground.mode === 'blur') {
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.blurStrengthLabel,
              value: this.config.virtualBackground.blurStrength,
              minVal: 0.0,
              maxVal: 1.0,
              stepVal: 0.05,
              onValueChange: (val: number) => {
                this.updateBeautyField((next) => {
                  next.virtualBackground.blurStrength = val;
                });
              },
              onDragStateChange: (d: boolean) => {
                this.handleChildSliderDrag(d);
              }
            })
          }

          if (this.config.virtualBackground.mode === 'blur' || this.config.virtualBackground.mode === 'image') {
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.edgeFeatherLabel,
              value: this.config.virtualBackground.edgeFeather,
              minVal: 0.0,
              maxVal: 1.0,
              stepVal: 0.05,
              onValueChange: (val: number) => {
                this.updateBeautyField((next) => {
                  next.virtualBackground.edgeFeather = val;
                });
              },
              onDragStateChange: (d: boolean) => {
                this.handleChildSliderDrag(d);
              }
            })
          }
          }
          .width('100%')
          .padding({ bottom: Math.max(20, this.bottomSafeInsetVp + 16) })
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
      } else if (this.activeTab === 1) {
        Scroll() {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Text(this.strings.beautyEnableLabel)
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Button(this.strings.beautyResetBtn)
                .height(28)
                .fontSize(11)
                .fontColor(this.palette().textSub)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(8)
                .padding({ left: 10, right: 10 })
                .onClick(() => {
                  this.onResetBeauty();
                })
              Toggle({ type: ToggleType.Switch, isOn: this.config.beauty.enabled })
                .selectedColor(this.palette().accent)
                .onChange((isOn: boolean) => {
                  this.updateBeautyField((next) => {
                    next.beauty.enabled = isOn;
                  });
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Column({ space: 6 }) {
              Text(this.lutPresetLabelText())
                .fontSize(12.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .width('100%')
              CohavoraComboBox({
                themeMode: this.themeMode,
                selectedTitle: this.lutOptionTitle(this.config.beauty.lutId.trim()),
                items: this.buildLutComboItems(),
                onChoose: (presetId: string) => {
                  this.updateBeautyField((n) => {
                    n.beauty.lutId = presetId;
                    if (presetId.length > 0) {
                      n.beauty.enabled = true;
                      if (n.beauty.lutStrength <= 1e-4) {
                        n.beauty.lutStrength = 0.65;
                      }
                    } else {
                      n.beauty.lutStrength = 0.0;
                    }
                  });
                }
              })
            }
            .width('100%')
            .padding({ left: 12, right: 12, top: 8, bottom: 8 })
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)

            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautySmooth,
              value: this.config.beauty.smooth,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.smooth = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautyWhiten,
              value: this.config.beauty.whiten,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.whiten = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautyRosiness,
              value: this.config.beauty.rosiness,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.rosiness = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautySharpen,
              value: this.config.beauty.sharpen,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.sharpen = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautyLutStrength,
              value: this.config.beauty.lutStrength,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.lutStrength = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautyBacklight ?? AppStrings.get('effects_beauty_backlight'),
              value: this.config.beauty.backlight ?? 0.0,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.backlight = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.beautyUnderEye ?? AppStrings.get('effects_beauty_under_eye'),
              value: this.config.beauty.underEye ?? 0.0,
              enabledState: this.config.beauty.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.beauty.underEye = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })

            Row({ space: 8 }) {
              Text(this.strings.beautyFineRetouchTitle ?? AppStrings.get('effects_beauty_fine_retouch'))
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Text(this.fineRetouchExpanded ? '▲' : '▼')
                .fontSize(11)
                .fontColor(this.palette().textSub)
            }
            .width('100%')
            .padding({ left: 12, right: 12, top: 8, bottom: 8 })
            .borderRadius(10)
            .backgroundColor(this.palette().surfaceAlt)
            .onClick(() => {
              this.fineRetouchExpanded = !this.fineRetouchExpanded;
            })

            if (this.fineRetouchExpanded) {
              EffectSliderRowV2({
                themeMode: this.themeMode,
                label: this.strings.beautyTeethWhiten ?? AppStrings.get('effects_beauty_teeth_whiten'),
                value: this.config.beauty.teethWhiten ?? 0.0,
                enabledState: this.config.beauty.enabled,
                onValueChange: (v: number) => {
                  this.updateBeautyField((n) => { n.beauty.teethWhiten = v; });
                },
                onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
              })
              EffectSliderRowV2({
                themeMode: this.themeMode,
                label: this.strings.beautyEyeBrighten ?? AppStrings.get('effects_beauty_eye_brighten'),
                value: this.config.beauty.eyeBrighten ?? 0.0,
                enabledState: this.config.beauty.enabled,
                onValueChange: (v: number) => {
                  this.updateBeautyField((n) => { n.beauty.eyeBrighten = v; });
                },
                onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
              })
              EffectSliderRowV2({
                themeMode: this.themeMode,
                label: this.strings.beautyNasolabial ?? AppStrings.get('effects_beauty_nasolabial'),
                value: this.config.beauty.nasolabial ?? 0.0,
                enabledState: this.config.beauty.enabled,
                onValueChange: (v: number) => {
                  this.updateBeautyField((n) => { n.beauty.nasolabial = v; });
                },
                onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
              })
            }
          }
          .width('100%')
          .padding({ bottom: Math.max(20, this.bottomSafeInsetVp + 16) })
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
      } else if (this.activeTab === 2) {
        Scroll() {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.strings.reshapeEnableLabel)
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(this.strings.reshapeSingleFaceHint)
                  .fontSize(10.5)
                  .fontColor(this.palette().textMuted)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)

              Button(this.strings.reshapeResetBtn)
                .height(28)
                .fontSize(11)
                .fontColor(this.palette().textSub)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(8)
                .padding({ left: 10, right: 10 })
                .onClick(() => {
                  this.onResetReshape();
                })

              Toggle({ type: ToggleType.Switch, isOn: this.config.reshape.enabled })
                .selectedColor(this.palette().accent)
                .onChange((isOn: boolean) => {
                  this.updateBeautyField((next) => {
                    next.reshape.enabled = isOn;
                  });
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeSlimFace,
              value: this.config.reshape.slimFace,
              minVal: 0.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.slimFace = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeJawSlim,
              value: this.config.reshape.jawSlim,
              minVal: 0.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.jawSlim = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeChinLength,
              value: this.config.reshape.chinLength,
              minVal: -1.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.chinLength = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeEyeEnlarge,
              value: this.config.reshape.eyeEnlarge,
              minVal: 0.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.eyeEnlarge = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeNoseSlim,
              value: this.config.reshape.noseSlim,
              minVal: 0.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.noseSlim = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeMouthWidth,
              value: this.config.reshape.mouthWidth,
              minVal: -1.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.mouthWidth = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeForehead,
              value: this.config.reshape.forehead,
              minVal: -1.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.forehead = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
            EffectSliderRowV2({
              themeMode: this.themeMode,
              label: this.strings.reshapeBrowLift,
              value: this.config.reshape.browLift,
              minVal: -1.0,
              maxVal: 1.0,
              enabledState: this.config.reshape.enabled,
              onValueChange: (v: number) => {
                this.updateBeautyField((n) => { n.reshape.browLift = v; });
              },
              onDragStateChange: (d: boolean) => { this.handleChildSliderDrag(d); }
            })
          }
          .width('100%')
          .padding({ bottom: Math.max(20, this.bottomSafeInsetVp + 16) })
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
      } else {
        Column({ space: 10 }) {
          if (this.pluginCatalog.length === 0) {
            Text(this.strings.pluginsEmptyHint)
              .fontSize(12)
              .fontColor(this.palette().textMuted)
              .padding(12)
              .width('100%')
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
          } else {
            List({ space: 8 }) {
              Repeat<VideoPluginCatalogItem>(this.pluginCatalog)
                .each((ri: RepeatItem<VideoPluginCatalogItem>) => {
                  ListItem() {
                    VideoPluginCatalogDelegate({
                      themeMode: this.themeMode,
                      item: ri.item,
                      strings: this.strings,
                      onToggleActive: (pid: string, active: boolean) => {
                        this.onSetPluginActive(pid, active);
                      },
                      onInspectSchema: (pid: string) => {
                        this.onInspectPluginSchema(pid);
                      }
                    })
                  }
                })
                .key((item: VideoPluginCatalogItem) =>
                  `${item.pluginId}_${item.version}_${item.active ? 1 : 0}_${item.e2eeBlocked ? 1 : 0}`
                )
                .virtualScroll(buildRepeatVirtualScrollOptions(this.pluginCatalog.length, true))
            }
            .width('100%')
            .constraintSize({ maxHeight: 190 })
            .cachedCount(4)
            .scrollBar(BarState.Off)
          }

          Text(this.strings.schemaSectionTitle)
            .fontSize(12.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          if (this.schemaControls.length === 0) {
            Text(this.strings.schemaEmptyHint)
              .fontSize(11.5)
              .fontColor(this.palette().textMuted)
              .width('100%')
          } else {
            List({ space: 6 }) {
              Repeat<VideoSchemaControlItem>(this.schemaControls)
                .each((ri: RepeatItem<VideoSchemaControlItem>) => {
                  ListItem() {
                    SchemaControlRowDelegate({
                      themeMode: this.themeMode,
                      control: ri.item,
                      onUpdateValue: (path: string, val: string) => {
                        this.onUpdateSchemaValue(path, val);
                      },
                      onDragStateChange: (d: boolean) => {
                        this.handleChildSliderDrag(d);
                      }
                    })
                  }
                })
                .key((item: VideoSchemaControlItem) => `${item.path}_${item.currentValue}`)
                .virtualScroll(buildRepeatVirtualScrollOptions(this.schemaControls.length, true))
            }
            .width('100%')
            .constraintSize({ maxHeight: 160 })
            .cachedCount(4)
            .scrollBar(BarState.Off)
          }
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ bottom: Math.max(12, this.bottomSafeInsetVp + 8) })
      }
    }
    .width('100%')
    .height('100%')
    .padding({ left: 16, right: 16, top: 14, bottom: 8 })
    .backgroundColor(this.transparentSurface ? Color.Transparent : this.palette().surface)
  }
}
