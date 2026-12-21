// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { LengthMetrics } from '@kit.ArkUI';
import { fileIo as fs, picker } from '@kit.CoreFileKit';
import {
  AppStrings,
  AppearanceMode,
  buildRepeatVirtualScrollOptions
} from 'core_model';
import {
  CohavoraPalette,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { SettingsComboBox } from '../SettingsDelegates';
import { SettingsChoiceOptionItem } from '../SettingsTypes';

export interface SettingsAudio3aDirectiveState {
  keepPlatformAec: boolean;
  disablePlatformNs: boolean;
  keepPlatformAgc: boolean;
}

export interface SettingsAudioDiagnosticsState {
  activeNsBackend: number;
  framesProcessed: number;
  framesFailed: number;
  framesBypassed: number;
  lockWaitP50Us: number;
  lockWaitP99Us: number;
  lockWaitMaxUs: number;
  frameTimeP50Us: number;
  frameTimeP99Us: number;
  frameTimeMaxUs: number;
  auxSinkP50Us: number;
  auxSinkP99Us: number;
  auxSinkMaxUs: number;
  pluginErrors: number;
  pluginFaulted: boolean;
}

export interface SettingsVideoSummaryState {
  runtimeBound: boolean;
  videoSourceAttached: boolean;
  virtualBgMode: string;
  beautyActive: boolean;
  reshapeActive: boolean;
  activeExternalPluginId: string;
  e2eeRequired: boolean;
  lutId?: string;
  lutStrength?: number;
  videoDiagnosticsJson?: string;
}

export interface SettingsPluginCatalogItem {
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

export interface DenoiseModeOptionItem {
  mode: string;
  title: string;
  subtitle: string;
  selected: boolean;
}

export interface MediaEffectsSettingsStrings {
  sectionTitle: string;
  denoiseGroupTitle: string;
  modeOffTitle: string;
  modeOffSub: string;
  modeRnnoiseTitle: string;
  modeRnnoiseSub: string;
  modeGtcrnTitle: string;
  modeGtcrnSub: string;
  modePluginTitle: string;
  modePluginSub: string;
  hw3aSummaryPrefix: string;
  hw3aKeepAec: string;
  hw3aDisableOsNs: string;
  hw3aKeepOsNs: string;
  hw3aKeepAgc: string;
  pluginCatalogTitle: string;
  importChvpackBtn: string;
  refreshCatalogBtn: string;
  lastImportedPrefix: string;
  e2eeBlockedBannerPrefix: string;
  pluginsEmptyHint: string;
  badgeBuiltin: string;
  badgeSigned: string;
  badgeUnsigned: string;
  badgeE2eeBlocked: string;
  badgeActive: string;
  activateBtn: string;
  deactivateBtn: string;
  diagGroupTitle: string;
  refreshDiagBtn: string;
  diagNoAudioBound: string;
  diagBackendLabel: string;
  diagFramesLabel: string;
  diagLockWaitLabel: string;
  diagFrameTimeLabel: string;
  diagAuxSinkLabel: string;
  diagPluginErrorsLabel: string;
  diagFaultedBadge: string;
  diagHealthyBadge: string;
  videoSummaryTitle: string;
  videoBoundLabel: string;
  videoUnboundLabel: string;
  videoSourceAttachedLabel: string;
  videoSourceDetachedLabel: string;
  importFailedMessage: string;
  lutNaturalTag?: string;
  lutClearTag?: string;
  lutWarmTag?: string;
  videoDiagRealModel?: string;
  videoDiagDownloading?: string;
  videoDiagFallback?: string;
}

export function defaultMediaEffectsSettingsStrings(
  lang: 'zh' | 'en' = AppStrings.currentLanguageCode()
): MediaEffectsSettingsStrings {
  if (lang === 'en') {
    return {
      sectionTitle: 'AI Audio Denoise & Media Plugins',
      denoiseGroupTitle: 'Uplink AI Noise Suppression',
      modeOffTitle: 'Off',
      modeOffSub: 'Bypass AI denoise (hardware / standard WebRTC APM)',
      modeRnnoiseTitle: 'RNNoise (Built-in)',
      modeRnnoiseSub: 'Zero-dependency BSD-3-Clause causal spectral suppressor',
      modeGtcrnTitle: 'GTCRN (Recommended)',
      modeGtcrnSub: 'Lightweight <500KB streaming neural speech enhancement',
      modePluginTitle: 'External Audio Plugin',
      modePluginSub: 'Use signed .chvpack / vendor audio processor',
      hw3aSummaryPrefix: '3A Directive: ',
      hw3aKeepAec: 'HW AEC On',
      hw3aDisableOsNs: 'OS NS Off (Anti-Double-NS)',
      hw3aKeepOsNs: 'OS NS Auto',
      hw3aKeepAgc: 'HW AGC On',
      pluginCatalogTitle: 'Plugin & Model Pack Catalog (.chvpack)',
      importChvpackBtn: 'Import .chvpack',
      refreshCatalogBtn: 'Refresh',
      lastImportedPrefix: 'Last imported pack: ',
      e2eeBlockedBannerPrefix: 'Blocked in E2EE room: ',
      pluginsEmptyHint: 'No media plugins discovered yet.',
      badgeBuiltin: 'Built-in',
      badgeSigned: 'Ed25519 Signed',
      badgeUnsigned: 'Unsigned',
      badgeE2eeBlocked: 'E2EE Blocked',
      badgeActive: 'Active',
      activateBtn: 'Enable',
      deactivateBtn: 'Disable',
      diagGroupTitle: 'Audio & Video Pipeline Diagnostics',
      refreshDiagBtn: 'Refresh Stats',
      diagNoAudioBound: 'Audio uplink source inactive (join a call or start mic test to sample).',
      diagBackendLabel: 'Active NS Backend',
      diagFramesLabel: 'Frames (Processed / Failed / Bypassed)',
      diagLockWaitLabel: 'APM Lock Wait (P50 / P99 / Max)',
      diagFrameTimeLabel: 'Denoise Frame Time (P50 / P99 / Max)',
      diagAuxSinkLabel: 'Aux Sink Time (P50 / P99 / Max)',
      diagPluginErrorsLabel: 'Plugin Errors',
      diagFaultedBadge: 'Circuit Faulted',
      diagHealthyBadge: 'Healthy',
      videoSummaryTitle: 'Video Effects Pipeline',
      videoBoundLabel: 'Kernel Runtime Bound',
      videoUnboundLabel: 'Runtime Idle',
      videoSourceAttachedLabel: 'VideoSource Interceptor Attached',
      videoSourceDetachedLabel: 'VideoSource Passthrough',
      importFailedMessage: 'Failed to copy or open selected .chvpack file',
      lutNaturalTag: 'Filter: Natural',
      lutClearTag: 'Filter: Clear',
      lutWarmTag: 'Filter: Warm',
      videoDiagRealModel: 'AI Model Active',
      videoDiagDownloading: 'Downloading Pack',
      videoDiagFallback: 'Lite Fallback'
    };
  }
  return {
    sectionTitle: 'AI 降噪与音视频插件宿主',
    denoiseGroupTitle: '上行 AI 降噪模式',
    modeOffTitle: '关闭',
    modeOffSub: '停用 AI 降噪（沿用系统硬件或 WebRTC 标准降噪）',
    modeRnnoiseTitle: 'RNNoise（内置保底）',
    modeRnnoiseSub: '零外部权重开箱可用 · 24 带因果谱增强',
    modeGtcrnTitle: 'GTCRN（推荐）',
    modeGtcrnSub: '超轻量流式神经网络降噪（<500KB 模型包）',
    modePluginTitle: '外部音频插件',
    modePluginSub: '启用已签名 .chvpack 或第三方商业音频处理模块',
    hw3aSummaryPrefix: '硬件 3A 协同：',
    hw3aKeepAec: '保留硬件 AEC',
    hw3aDisableOsNs: '关闭系统 NS（防双重吞字）',
    hw3aKeepOsNs: '系统 NS 自动',
    hw3aKeepAgc: '保留硬件 AGC',
    pluginCatalogTitle: '插件与模型资产包目录（.chvpack）',
    importChvpackBtn: '导入 .chvpack',
    refreshCatalogBtn: '刷新',
    lastImportedPrefix: '已导入模型包：',
    e2eeBlockedBannerPrefix: '强制 E2EE 会议已阻断未签名插件：',
    pluginsEmptyHint: '暂未探测到已注册媒体插件。',
    badgeBuiltin: '内置',
    badgeSigned: 'Ed25519 已签名',
    badgeUnsigned: '未签名',
    badgeE2eeBlocked: 'E2EE 已阻断',
    badgeActive: '已启用',
    activateBtn: '启用',
    deactivateBtn: '停用',
    diagGroupTitle: '音视频处理管线实时诊断',
    refreshDiagBtn: '刷新统计',
    diagNoAudioBound: '上行 AudioSource 未绑定（入会或开启麦克风测试后输出帧耗时统计）。',
    diagBackendLabel: '当前生效降噪后端',
    diagFramesLabel: '帧计数（已处理 / 失败 / 旁路）',
    diagLockWaitLabel: 'APM 等锁耗时（P50 / P99 / Max）',
    diagFrameTimeLabel: 'AI 降噪单帧耗时（P50 / P99 / Max）',
    diagAuxSinkLabel: '辅助 Sink 耗时（P50 / P99 / Max）',
    diagPluginErrorsLabel: '插件异常计数',
    diagFaultedBadge: '已熔断回退',
    diagHealthyBadge: '运行正常',
    videoSummaryTitle: '视频特效拦截器状态',
    videoBoundLabel: 'Kernel Runtime 已就绪',
    videoUnboundLabel: 'Runtime 未绑定',
    videoSourceAttachedLabel: 'VideoSource 特效已挂载',
    videoSourceDetachedLabel: 'VideoSource 直通态',
    importFailedMessage: '读取或复制所选 .chvpack 文件失败',
    lutNaturalTag: '滤镜：自然',
    lutClearTag: '滤镜：清透',
    lutWarmTag: '滤镜：暖阳',
    videoDiagRealModel: 'AI 模型已激活',
    videoDiagDownloading: '模型包下载中',
    videoDiagFallback: '轻量回退'
  };
}

export function createDefaultAudio3aState(): SettingsAudio3aDirectiveState {
  return {
    keepPlatformAec: true,
    disablePlatformNs: false,
    keepPlatformAgc: true
  };
}

export function createDefaultVideoSummaryState(): SettingsVideoSummaryState {
  return {
    runtimeBound: false,
    videoSourceAttached: false,
    virtualBgMode: 'off',
    beautyActive: false,
    reshapeActive: false,
    activeExternalPluginId: '',
    e2eeRequired: false,
    lutId: '',
    lutStrength: 0.0,
    videoDiagnosticsJson: ''
  };
}

function extractVideoDiagActivationMode(rawJson: string): string {
  const trimmed: string = rawJson.trim();
  if (trimmed.length === 0) {
    return '';
  }
  try {
    const parsed: Object | null = JSON.parse(trimmed) as Object | null;
    if (parsed !== null && typeof parsed === 'object' && !Array.isArray(parsed)) {
      const rec: Record<string, Object> = parsed as Record<string, Object>;
      const val: Object | undefined = rec['activation_mode'];
      if (typeof val === 'string') {
        return val;
      }
    }
  } catch (_) {
    // Ignore invalid diagnostics JSON.
  }
  return '';
}

export function createPlaceholderDenoiseOption(): DenoiseModeOptionItem {
  return {
    mode: 'gtcrn',
    title: 'GTCRN',
    subtitle: '',
    selected: true
  };
}

export function createPlaceholderSettingsPlugin(): SettingsPluginCatalogItem {
  return {
    pluginId: '',
    version: '1.0.0',
    moduleLabel: '',
    capabilitiesMask: 0,
    isBuiltin: true,
    isSignedVerified: true,
    active: false,
    e2eeBlocked: false,
    supportsAudio: true,
    supportsVideo: false,
    supportsInference: false,
    isTrustedForE2ee: true
  };
}

function backendDisplayName(code: number): string {
  if (code === 1) {
    return 'WebRTC High';
  }
  if (code === 2) {
    return 'WebRTC Fallback';
  }
  if (code === 3) {
    return 'AI Plugin';
  }
  return 'Disabled';
}

/**
 * MVD row delegate for AI denoise mode options.
 */
@ReusableV2
@ComponentV2
export struct DenoiseModeOptionDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: DenoiseModeOptionItem = createPlaceholderDenoiseOption();

  @Event onChooseMode: (mode: string) => void = (_mode: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 2 }) {
        Text(this.item.title)
          .fontSize(13)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
          .width('100%')
        if (this.item.subtitle.length > 0) {
          Text(this.item.subtitle)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .width('100%')
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.item.selected) {
        Text('✓')
          .fontSize(15)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
      }
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(12)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selected ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onChooseMode(this.item.mode);
    })
  }
}

/**
 * MVD row delegate for plugin catalog entries in Settings.
 */
@ReusableV2
@ComponentV2
export struct SettingsPluginItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: SettingsPluginCatalogItem = createPlaceholderSettingsPlugin();
  @Param strings: MediaEffectsSettingsStrings = defaultMediaEffectsSettingsStrings();

  @Event onToggleActive: (pluginId: string, active: boolean) => void =
    (_pid: string, _act: boolean) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private titleText(): string {
    return this.item.moduleLabel.trim().length > 0
      ? this.item.moduleLabel
      : this.item.pluginId;
  }

  private capSummary(): string {
    const tags: Array<string> = [];
    if (this.item.supportsAudio) {
      tags.push('Audio');
    }
    if (this.item.supportsVideo) {
      tags.push('Video');
    }
    if (this.item.supportsInference) {
      tags.push('NPU/AI');
    }
    return tags.length > 0 ? tags.join(' · ') : 'Plugin';
  }

  build() {
    Column({ space: 6 }) {
      Row({ space: 8 }) {
        Column({ space: 2 }) {
          Text(this.titleText())
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.active ? this.palette().accent : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
          Text(`${this.item.pluginId} · v${this.item.version} · ${this.capSummary()}`)
            .fontSize(10.5)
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
    .padding(10)
    .borderRadius(12)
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
 * Settings section (@ComponentV2 + MVD Repeat lists) for AI Denoise mode,
 * plugin catalog + .chvpack DocumentViewPicker import, and A/V diagnostics summary.
 */
@ComponentV2
export struct MediaEffectsSettingsSection {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param audioDenoiseMode: string = 'gtcrn';
  @Param audioSourceBound: boolean = false;
  @Param directive3a: SettingsAudio3aDirectiveState = createDefaultAudio3aState();
  @Param audioDiagnostics: SettingsAudioDiagnosticsState | null = null;
  @Param videoSummary: SettingsVideoSummaryState = createDefaultVideoSummaryState();
  @Param pluginCatalog: Array<SettingsPluginCatalogItem> = [];
  @Param lastImportedPackId: string = '';
  @Param e2eeBlockedPluginId: string = '';
  @Param statusMessage: string = '';
  @Param strings: MediaEffectsSettingsStrings = defaultMediaEffectsSettingsStrings();

  @Event onSelectDenoiseMode: (mode: string) => void = (_mode: string) => {};
  @Event onImportChvpack: (sandboxPath: string, requireE2eeSignature: boolean) => void =
    (_path: string, _reqSig: boolean) => {};
  @Event onRefreshCatalog: () => void = () => {};
  @Event onSetPluginActive: (pluginId: string, active: boolean) => void =
    (_pid: string, _act: boolean) => {};
  @Event onRefreshDiagnostics: () => void = () => {};

  @Local private localNotice: string = '';

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private buildDenoiseModeOptions(): Array<DenoiseModeOptionItem> {
    return [
      {
        mode: 'off',
        title: this.strings.modeOffTitle,
        subtitle: this.strings.modeOffSub,
        selected: this.audioDenoiseMode === 'off'
      },
      {
        mode: 'rnnoise',
        title: this.strings.modeRnnoiseTitle,
        subtitle: this.strings.modeRnnoiseSub,
        selected: this.audioDenoiseMode === 'rnnoise'
      },
      {
        mode: 'gtcrn',
        title: this.strings.modeGtcrnTitle,
        subtitle: this.strings.modeGtcrnSub,
        selected: this.audioDenoiseMode === 'gtcrn'
      },
      {
        mode: 'plugin',
        title: this.strings.modePluginTitle,
        subtitle: this.strings.modePluginSub,
        selected: this.audioDenoiseMode === 'plugin'
      }
    ];
  }

  private selectedDenoiseOption(): DenoiseModeOptionItem {
    const options: Array<DenoiseModeOptionItem> = this.buildDenoiseModeOptions();
    for (let i: number = 0; i < options.length; i++) {
      if (options[i].selected) {
        return options[i];
      }
    }
    return options[0];
  }

  private buildDenoiseChoiceItems(): Array<SettingsChoiceOptionItem> {
    const options: Array<DenoiseModeOptionItem> = this.buildDenoiseModeOptions();
    const out: Array<SettingsChoiceOptionItem> = [];
    for (let i: number = 0; i < options.length; i++) {
      const opt: DenoiseModeOptionItem = options[i];
      out.push({
        id: opt.mode,
        title: opt.title,
        subtitle: opt.subtitle,
        selected: opt.selected,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: `cohavora_settings_denoise_${opt.mode}`
      });
    }
    return out;
  }

  private async pickAndImportChvpack(): Promise<void> {
    this.localNotice = '';
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(ctx);
      const selectOpts: picker.DocumentSelectOptions = new picker.DocumentSelectOptions();
      selectOpts.maxSelectNumber = 1;
      selectOpts.fileSuffixFilters = ['.chvpack', '.*'];
      const uris: Array<string> = await docPicker.select(selectOpts);
      if (uris.length === 0 || uris[0].length === 0) {
        return;
      }
      const pickedUri: string = uris[0];
      const packsDir: string = `${ctx.filesDir}/model_packs`;
      try {
        if (!fs.accessSync(packsDir)) {
          fs.mkdirSync(packsDir, true);
        }
      } catch (_) {
        try {
          fs.mkdirSync(packsDir, true);
        } catch (_) {
        }
      }
      const parts: Array<string> = pickedUri.split('/');
      const rawName: string = parts.length > 0 ? parts[parts.length - 1] : `pack_${Date.now()}.chvpack`;
      const safeName: string = rawName.replace(/[^A-Za-z0-9._-]/g, '_');
      const targetPath: string = `${packsDir}/${Date.now()}_${safeName}`;
      const srcFile: fs.File = await fs.open(pickedUri, fs.OpenMode.READ_ONLY);
      try {
        await fs.copyFile(srcFile.fd, targetPath);
      } finally {
        await fs.close(srcFile);
      }
      this.onImportChvpack(targetPath, this.videoSummary.e2eeRequired);
    } catch (_) {
      this.localNotice = this.strings.importFailedMessage;
    }
  }

  private resolveLutBadgeText(): string {
    if (!this.videoSummary.beautyActive || (this.videoSummary.lutStrength ?? 0.0) <= 1e-4) {
      return '';
    }
    const lid: string = (this.videoSummary.lutId ?? '').trim();
    if (lid === 'natural') {
      return this.strings.lutNaturalTag ?? AppStrings.get('effects_settings_lut_natural');
    }
    if (lid === 'clear') {
      return this.strings.lutClearTag ?? AppStrings.get('effects_settings_lut_clear');
    }
    if (lid === 'warm') {
      return this.strings.lutWarmTag ?? AppStrings.get('effects_settings_lut_warm');
    }
    return '';
  }

  private resolveVideoDiagBadgeText(): string {
    const mode: string = extractVideoDiagActivationMode(this.videoSummary.videoDiagnosticsJson ?? '');
    if (mode === 'real_model' || mode === 'platform_vision') {
      return this.strings.videoDiagRealModel ?? AppStrings.get('effects_video_diag_real_model');
    }
    if (mode === 'pack_downloading') {
      return this.strings.videoDiagDownloading ?? AppStrings.get('effects_video_diag_downloading');
    }
    if (mode === 'heuristic_fallback') {
      return this.strings.videoDiagFallback ?? AppStrings.get('effects_video_diag_fallback');
    }
    return '';
  }

  private resolveVideoDiagBadgeTone(): StatusBadgeTone {
    const mode: string = extractVideoDiagActivationMode(this.videoSummary.videoDiagnosticsJson ?? '');
    if (mode === 'real_model' || mode === 'platform_vision') {
      return StatusBadgeTone.SUCCESS;
    }
    if (mode === 'pack_downloading') {
      return StatusBadgeTone.WARNING;
    }
    return StatusBadgeTone.ACCENT;
  }

  @Builder
  private renderDiagMetricRow(label: string, valueText: string) {
    Row({ space: 8 }) {
      Text(label)
        .fontSize(11.5)
        .fontColor(this.palette().textSub)
        .layoutWeight(1)
      Text(valueText)
        .fontSize(11.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.palette().text)
    }
    .width('100%')
  }

  build() {
    Column({ space: 14 }) {
      Text(this.strings.sectionTitle)
        .fontSize(15)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      if (this.e2eeBlockedPluginId.length > 0) {
        Text(`${this.strings.e2eeBlockedBannerPrefix}${this.e2eeBlockedPluginId}`)
          .fontSize(11.5)
          .fontColor(this.palette().danger)
          .backgroundColor(this.palette().dangerSoft)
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

      // 1. AI Denoise Mode Selector (ComboBox + 3A Policy Wrap)
      Column({ space: 8 }) {
        Text(this.strings.denoiseGroupTitle)
          .fontSize(13)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        SettingsComboBox({
          themeMode: this.themeMode,
          selectedTitle: this.selectedDenoiseOption().title,
          selectedSubtitle: this.selectedDenoiseOption().subtitle,
          items: this.buildDenoiseChoiceItems(),
          triggerTag: 'cohavora_settings_denoise_combo',
          onChoose: (id: string) => {
            this.onSelectDenoiseMode(id);
          }
        })

        Flex({
          direction: FlexDirection.Row,
          wrap: FlexWrap.Wrap,
          justifyContent: FlexAlign.Start,
          alignItems: ItemAlign.Center,
          space: { main: LengthMetrics.vp(6), cross: LengthMetrics.vp(6) }
        }) {
          if (this.directive3a.keepPlatformAec) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.strings.hw3aKeepAec,
              tone: StatusBadgeTone.SUCCESS
            })
          }
          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.directive3a.disablePlatformNs
              ? this.strings.hw3aDisableOsNs
              : this.strings.hw3aKeepOsNs,
            tone: this.directive3a.disablePlatformNs ? StatusBadgeTone.ACCENT : StatusBadgeTone.NEUTRAL
          })
          if (this.directive3a.keepPlatformAgc) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.strings.hw3aKeepAgc,
              tone: StatusBadgeTone.NEUTRAL
            })
          }
        }
        .width('100%')
      }
      .width('100%')
      .padding(12)
      .borderRadius(16)
      .backgroundColor(this.palette().surface)
      .border({ width: 1, color: this.palette().border })

      // 2. Plugin Catalog & .chvpack Importer
      Column({ space: 8 }) {
        Row({ space: 8 }) {
          Text(this.strings.pluginCatalogTitle)
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)

          Button(this.strings.refreshCatalogBtn)
            .height(28)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(8)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.onRefreshCatalog();
            })

          Button(this.strings.importChvpackBtn)
            .height(28)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(8)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.pickAndImportChvpack().catch(() => {});
            })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (this.lastImportedPackId.length > 0) {
          Text(`${this.strings.lastImportedPrefix}${this.lastImportedPackId}`)
            .fontSize(11)
            .fontColor(this.palette().success)
            .width('100%')
        }

        if (this.pluginCatalog.length === 0) {
          Text(this.strings.pluginsEmptyHint)
            .fontSize(11.5)
            .fontColor(this.palette().textMuted)
            .width('100%')
        } else {
          List({ space: 6 }) {
            Repeat<SettingsPluginCatalogItem>(this.pluginCatalog)
              .each((ri: RepeatItem<SettingsPluginCatalogItem>) => {
                ListItem() {
                  SettingsPluginItemDelegate({
                    themeMode: this.themeMode,
                    item: ri.item,
                    strings: this.strings,
                    onToggleActive: (pid: string, active: boolean) => {
                      this.onSetPluginActive(pid, active);
                    }
                  })
                }
              })
              .key((item: SettingsPluginCatalogItem) =>
                `${item.pluginId}_${item.version}_${item.active ? 1 : 0}_${item.e2eeBlocked ? 1 : 0}`
              )
              .virtualScroll(buildRepeatVirtualScrollOptions(this.pluginCatalog.length, true))
          }
          .width('100%')
          .constraintSize({ maxHeight: 240 })
          .cachedCount(4)
        }
      }
      .width('100%')
      .padding(12)
      .borderRadius(16)
      .backgroundColor(this.palette().surface)
      .border({ width: 1, color: this.palette().border })

      // 3. Audio / Video Pipeline Diagnostics Summary
      Column({ space: 8 }) {
        Row({ space: 8 }) {
          Text(this.strings.diagGroupTitle)
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)

          if (this.audioDiagnostics !== null) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.audioDiagnostics.pluginFaulted
                ? this.strings.diagFaultedBadge
                : this.strings.diagHealthyBadge,
              tone: this.audioDiagnostics.pluginFaulted
                ? StatusBadgeTone.DANGER
                : StatusBadgeTone.SUCCESS
            })
          }

          Button(this.strings.refreshDiagBtn)
            .height(28)
            .fontSize(11)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .borderRadius(8)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.onRefreshDiagnostics();
            })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (!this.audioSourceBound || this.audioDiagnostics === null) {
          Text(this.strings.diagNoAudioBound)
            .fontSize(11.5)
            .fontColor(this.palette().textMuted)
            .width('100%')
        } else {
          Column({ space: 4 }) {
            this.renderDiagMetricRow(
              this.strings.diagBackendLabel,
              backendDisplayName(this.audioDiagnostics.activeNsBackend)
            )
            this.renderDiagMetricRow(
              this.strings.diagFramesLabel,
              `${this.audioDiagnostics.framesProcessed} / ${this.audioDiagnostics.framesFailed} / ${this.audioDiagnostics.framesBypassed}`
            )
            this.renderDiagMetricRow(
              this.strings.diagLockWaitLabel,
              `${this.audioDiagnostics.lockWaitP50Us} / ${this.audioDiagnostics.lockWaitP99Us} / ${this.audioDiagnostics.lockWaitMaxUs} us`
            )
            this.renderDiagMetricRow(
              this.strings.diagFrameTimeLabel,
              `${this.audioDiagnostics.frameTimeP50Us} / ${this.audioDiagnostics.frameTimeP99Us} / ${this.audioDiagnostics.frameTimeMaxUs} us`
            )
            this.renderDiagMetricRow(
              this.strings.diagAuxSinkLabel,
              `${this.audioDiagnostics.auxSinkP50Us} / ${this.audioDiagnostics.auxSinkP99Us} / ${this.audioDiagnostics.auxSinkMaxUs} us`
            )
            this.renderDiagMetricRow(
              this.strings.diagPluginErrorsLabel,
              String(this.audioDiagnostics.pluginErrors)
            )
          }
          .width('100%')
          .padding(10)
          .borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt)
        }

        Column({ space: 4 }) {
          Text(this.strings.videoSummaryTitle)
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .width('100%')
          Flex({
            direction: FlexDirection.Row,
            wrap: FlexWrap.Wrap,
            justifyContent: FlexAlign.Start,
            alignItems: ItemAlign.Center,
            space: { main: LengthMetrics.vp(6), cross: LengthMetrics.vp(6) }
          }) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.videoSummary.runtimeBound
                ? this.strings.videoBoundLabel
                : this.strings.videoUnboundLabel,
              tone: this.videoSummary.runtimeBound ? StatusBadgeTone.SUCCESS : StatusBadgeTone.NEUTRAL
            })
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.videoSummary.videoSourceAttached
                ? this.strings.videoSourceAttachedLabel
                : this.strings.videoSourceDetachedLabel,
              tone: this.videoSummary.videoSourceAttached ? StatusBadgeTone.ACCENT : StatusBadgeTone.NEUTRAL
            })
            if (this.resolveLutBadgeText().length > 0) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: this.resolveLutBadgeText(),
                tone: StatusBadgeTone.ACCENT
              })
            }
            if (this.resolveVideoDiagBadgeText().length > 0) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: this.resolveVideoDiagBadgeText(),
                tone: this.resolveVideoDiagBadgeTone()
              })
            }
          }
          .width('100%')

          Text(
            `BG=${this.videoSummary.virtualBgMode} · Beauty=${this.videoSummary.beautyActive ? 'ON' : 'OFF'} · Reshape=${this.videoSummary.reshapeActive ? 'ON' : 'OFF'}`
          )
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
        .width('100%')
        .padding(10)
        .borderRadius(12)
        .backgroundColor(this.palette().surfaceAlt)
      }
      .width('100%')
      .padding(12)
      .borderRadius(16)
      .backgroundColor(this.palette().surface)
      .border({ width: 1, color: this.palette().border })
    }
    .width('100%')
  }
}
