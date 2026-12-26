// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import { fileIo } from '@kit.CoreFileKit';
import { image } from '@kit.ImageKit';
import { http } from '@kit.NetworkKit';
import {
  AudioNsBackend,
  AudioNsMode,
  CohavoraLogger,
  CohavoraNativeAbiError,
  MediaEffectNativeBridge,
  NativeAudioUplinkDiagnostics,
  NativePlatform3aDirective
} from 'core_kernel';
import { JsonFieldReader } from 'core_network';

const ME_LOG_TAG: string = 'MediaEffectsController';
const MAX_PACK_DOWNLOAD_BYTES: number = 32 * 1024 * 1024;
const MAX_PACK_DOWNLOAD_REDIRECTS: number = 5;
const MAX_PACK_URL_LEN: number = 2048;

export const KERNEL_STATUS_OK: number = 0;
export const KERNEL_STATUS_INVALID_ARGUMENT: number = 1;
export const KERNEL_STATUS_INVALID_STATE: number = 2;
export const KERNEL_STATUS_INIT_FAILED: number = 3;
export const KERNEL_STATUS_INTERNAL_ERROR: number = 4;
export const KERNEL_STATUS_E2EE_FAILED: number = 11;
export const KERNEL_STATUS_UNSUPPORTED: number = 13;
export const KERNEL_STATUS_QUEUE_FULL: number = 14;
export const KERNEL_STATUS_NOT_FOUND: number = 15;

export const BUILTIN_AUDIO_DENOISE_PLUGIN_ID: string = 'cohavora.builtin.audio_denoise';
export const BUILTIN_VIDEO_EFFECT_SCHEMA_ID: string = 'builtin.video_effect';
export const BUILTIN_VISION_EFFECT_PACK_ID: string = 'cohavora.vision.effects.v1';

export const PLUGIN_CAP_AUDIO_EFFECT: number = 1;
export const PLUGIN_CAP_VIDEO_EFFECT: number = 2;
export const PLUGIN_CAP_INFERENCE_PROVIDER: number = 4;

export enum VirtualBackgroundModeUi {
  OFF = 'off',
  BLUR = 'blur',
  IMAGE = 'image',
  PLUGIN = 'plugin'
}

export enum VirtualBackgroundPresetKind {
  OFF = 'off',
  BLUR = 'blur',
  IMAGE = 'image',
  PLUGIN = 'plugin'
}

export enum AudioDenoiseModeUi {
  OFF = 'off',
  RNNOISE = 'rnnoise',
  GTCRN = 'gtcrn',
  PLUGIN = 'plugin'
}

export interface VirtualBackgroundConfigUi {
  mode: VirtualBackgroundModeUi;
  blurStrength: number;
  imagePath: string;
  edgeFeather: number;
}

export interface SkinBeautyConfigUi {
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

export interface FaceReshapeConfigUi {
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

export interface ExternalPluginSelectionUi {
  activePluginId: string;
  active: boolean;
  pluginParamsJson: string;
}

export interface VideoEffectConfigUi {
  schemaVersion: number;
  virtualBackground: VirtualBackgroundConfigUi;
  beauty: SkinBeautyConfigUi;
  reshape: FaceReshapeConfigUi;
  externalPlugin: ExternalPluginSelectionUi;
}

export interface VirtualBackgroundPresetUi {
  id: string;
  title: string;
  kind: VirtualBackgroundPresetKind;
  imagePath: string;
  pluginId: string;
  swatchStartHex: string;
  swatchEndHex: string;
  isCustom: boolean;
  available: boolean;
}

export interface PluginCatalogItemUi {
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

export interface AudioUplinkDiagnosticsUi {
  activeNsBackend: AudioNsBackend;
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

export interface EffectSchemaOptionUi {
  value: string;
  label: string;
}

export interface EffectSchemaPropertyUi {
  key: string;
  path: string;
  type: string;
  label: string;
  defaultValue: string;
  minValue: number;
  maxValue: number;
  stepValue: number;
  options: Array<EffectSchemaOptionUi>;
  visibleWhenPath: string;
  visibleWhenEquals: string;
}

export interface EffectSchemaGroupUi {
  id: string;
  label: string;
  properties: Array<EffectSchemaPropertyUi>;
}

export interface VideoEffectDiagnosticsUi {
  activationMode: string;
  backendKind: string;
  hardwareAccelerated: boolean;
  packDownloading: boolean;
  realModelActive: boolean;
  circuitBroken: boolean;
}

export function parseVideoEffectDiagnosticsJson(raw: string): VideoEffectDiagnosticsUi | null {
  const text: string = raw.trim();
  if (text.length === 0) {
    return null;
  }
  const obj: Record<string, Object> | null = JsonFieldReader.parseRecord(text);
  if (obj === null) {
    return null;
  }
  return {
    activationMode: JsonFieldReader.str(obj, 'activation_mode', 'inactive'),
    backendKind: JsonFieldReader.str(obj, 'backend_kind', 'unknown'),
    hardwareAccelerated: JsonFieldReader.bool(obj, 'hardware_accelerated', false),
    packDownloading: JsonFieldReader.bool(obj, 'pack_downloading', false),
    realModelActive: JsonFieldReader.bool(obj, 'real_model_active', false),
    circuitBroken: JsonFieldReader.bool(obj, 'circuit_broken', false)
  };
}

function copyVideoEffectDiagnostics(src: VideoEffectDiagnosticsUi | null | undefined): VideoEffectDiagnosticsUi | null {
  if (src === undefined || src === null) {
    return null;
  }
  return {
    activationMode: src.activationMode,
    backendKind: src.backendKind,
    hardwareAccelerated: src.hardwareAccelerated,
    packDownloading: src.packDownloading,
    realModelActive: src.realModelActive,
    circuitBroken: src.circuitBroken
  };
}

export interface MediaEffectsUiState {
  runtimeBound: boolean;
  videoSourceAttached: boolean;
  audioSourceBound: boolean;
  e2eeRequired: boolean;
  videoConfig: VideoEffectConfigUi;
  virtualBgPresets: Array<VirtualBackgroundPresetUi>;
  catalog: Array<PluginCatalogItemUi>;
  selectedSchemaPluginId: string;
  selectedSchemaJson: string;
  audioDenoiseMode: AudioDenoiseModeUi;
  activeAudioPluginId: string;
  last3aDirective: NativePlatform3aDirective;
  audioDiagnostics: AudioUplinkDiagnosticsUi | null;
  lastImportedPackId: string;
  e2eeBlockedPluginId: string;
  lastActionStatus: number;
  lastActionMessage: string;
  lastActionError: boolean;
  videoDiagnosticsJson?: string;
  videoDiagnostics?: VideoEffectDiagnosticsUi | null;
}

export interface MediaEffectsControllerListener {
  onStateChanged: (state: MediaEffectsUiState) => void;
}

function clampRange(val: number, minVal: number, maxVal: number, fallback: number): number {
  if (!Number.isFinite(val)) {
    return fallback;
  }
  return Math.min(maxVal, Math.max(minVal, val));
}

export function parseVirtualBackgroundModeWire(raw: string): VirtualBackgroundModeUi {
  const lower: string = raw.trim().toLowerCase();
  if (lower === 'blur' || lower === '1') {
    return VirtualBackgroundModeUi.BLUR;
  }
  if (lower === 'image' || lower === 'img' || lower === '2') {
    return VirtualBackgroundModeUi.IMAGE;
  }
  if (lower === 'plugin' || lower === 'external' || lower === '3') {
    return VirtualBackgroundModeUi.PLUGIN;
  }
  return VirtualBackgroundModeUi.OFF;
}

export function createDefaultVirtualBackgroundConfig(): VirtualBackgroundConfigUi {
  return {
    mode: VirtualBackgroundModeUi.OFF,
    blurStrength: 0.65,
    imagePath: '',
    edgeFeather: 0.50
  };
}

export function createDefaultSkinBeautyConfig(): SkinBeautyConfigUi {
  return {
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
  };
}

export function createDefaultFaceReshapeConfig(): FaceReshapeConfigUi {
  return {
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
  };
}

export function createDefaultVideoEffectConfig(): VideoEffectConfigUi {
  return {
    schemaVersion: 1,
    virtualBackground: createDefaultVirtualBackgroundConfig(),
    beauty: createDefaultSkinBeautyConfig(),
    reshape: createDefaultFaceReshapeConfig(),
    externalPlugin: {
      activePluginId: '',
      active: false,
      pluginParamsJson: '{}'
    }
  };
}

function videoPluginParams(cfg: VideoEffectConfigUi): Record<string, Object> {
  const raw: string = cfg.externalPlugin.pluginParamsJson.trim();
  return raw.length > 0 ? (JsonFieldReader.parseRecord(raw) ?? {}) : {};
}

export function normalizeVideoEffectConfig(cfg: VideoEffectConfigUi): VideoEffectConfigUi {
  return normalizeVideoFields(cfg, videoPluginParams(cfg));
}

function normalizeVideoFields(cfg: VideoEffectConfigUi, params: Record<string, Object>): VideoEffectConfigUi {
  const cleanPluginId: string = cfg.externalPlugin.activePluginId.trim();
  return {
    schemaVersion: 1,
    virtualBackground: {
      mode: cfg.virtualBackground.mode,
      blurStrength: clampRange(cfg.virtualBackground.blurStrength, 0.0, 1.0, 0.65),
      imagePath: cfg.virtualBackground.imagePath.trim(),
      edgeFeather: clampRange(cfg.virtualBackground.edgeFeather, 0.0, 1.0, 0.50)
    },
    beauty: {
      enabled: cfg.beauty.enabled,
      smooth: clampRange(cfg.beauty.smooth, 0.0, 1.0, 0.0),
      whiten: clampRange(cfg.beauty.whiten, 0.0, 1.0, 0.0),
      rosiness: clampRange(cfg.beauty.rosiness, 0.0, 1.0, 0.0),
      sharpen: clampRange(cfg.beauty.sharpen, 0.0, 1.0, 0.0),
      lutStrength: clampRange(cfg.beauty.lutStrength, 0.0, 1.0, 0.0),
      lutId: cfg.beauty.lutId.trim(),
      backlight: clampRange(cfg.beauty.backlight ?? 0.0, 0.0, 1.0, 0.0),
      underEye: clampRange(cfg.beauty.underEye ?? 0.0, 0.0, 1.0, 0.0),
      teethWhiten: clampRange(cfg.beauty.teethWhiten ?? 0.0, 0.0, 1.0, 0.0),
      eyeBrighten: clampRange(cfg.beauty.eyeBrighten ?? 0.0, 0.0, 1.0, 0.0),
      nasolabial: clampRange(cfg.beauty.nasolabial ?? 0.0, 0.0, 1.0, 0.0)
    },
    reshape: {
      enabled: cfg.reshape.enabled,
      maxFaces: Math.min(2, Math.max(1, Math.round(cfg.reshape.maxFaces))),
      slimFace: clampRange(cfg.reshape.slimFace, 0.0, 1.0, 0.0),
      jawSlim: clampRange(cfg.reshape.jawSlim, 0.0, 1.0, 0.0),
      chinLength: clampRange(cfg.reshape.chinLength, -1.0, 1.0, 0.0),
      eyeEnlarge: clampRange(cfg.reshape.eyeEnlarge, 0.0, 1.0, 0.0),
      noseSlim: clampRange(cfg.reshape.noseSlim, 0.0, 1.0, 0.0),
      mouthWidth: clampRange(cfg.reshape.mouthWidth, -1.0, 1.0, 0.0),
      forehead: clampRange(cfg.reshape.forehead, -1.0, 1.0, 0.0),
      browLift: clampRange(cfg.reshape.browLift, -1.0, 1.0, 0.0)
    },
    externalPlugin: {
      activePluginId: cleanPluginId,
      active: cfg.externalPlugin.active && cleanPluginId.length > 0,
      pluginParamsJson: JSON.stringify(params)
    }
  };
}

export function isSkinBeautyIdentity(b: SkinBeautyConfigUi): boolean {
  if (!b.enabled) {
    return true;
  }
  return (
    Math.abs(b.smooth) <= 1e-4 &&
    Math.abs(b.whiten) <= 1e-4 &&
    Math.abs(b.rosiness) <= 1e-4 &&
    Math.abs(b.sharpen) <= 1e-4 &&
    Math.abs(b.lutStrength) <= 1e-4 &&
    Math.abs(b.backlight ?? 0.0) <= 1e-4 &&
    Math.abs(b.underEye ?? 0.0) <= 1e-4 &&
    Math.abs(b.teethWhiten ?? 0.0) <= 1e-4 &&
    Math.abs(b.eyeBrighten ?? 0.0) <= 1e-4 &&
    Math.abs(b.nasolabial ?? 0.0) <= 1e-4
  );
}

export function isFaceReshapeIdentity(r: FaceReshapeConfigUi): boolean {
  if (!r.enabled) {
    return true;
  }
  return (
    Math.abs(r.slimFace) <= 1e-4 &&
    Math.abs(r.jawSlim) <= 1e-4 &&
    Math.abs(r.chinLength) <= 1e-4 &&
    Math.abs(r.eyeEnlarge) <= 1e-4 &&
    Math.abs(r.noseSlim) <= 1e-4 &&
    Math.abs(r.mouthWidth) <= 1e-4 &&
    Math.abs(r.forehead) <= 1e-4 &&
    Math.abs(r.browLift) <= 1e-4
  );
}

export function hasAnyActiveVideoEffect(cfg: VideoEffectConfigUi): boolean {
  return (
    cfg.virtualBackground.mode !== VirtualBackgroundModeUi.OFF ||
    !isSkinBeautyIdentity(cfg.beauty) ||
    !isFaceReshapeIdentity(cfg.reshape) ||
    (cfg.externalPlugin.active && cfg.externalPlugin.activePluginId.length > 0)
  );
}

export function videoEffectConfigToJson(cfg: VideoEffectConfigUi): string {
  const pluginParamsRec: Record<string, Object> = videoPluginParams(cfg);
  const norm: VideoEffectConfigUi = normalizeVideoFields(cfg, pluginParamsRec);

  const vbObj: Record<string, Object> = {
    'mode': norm.virtualBackground.mode,
    'blur_strength': norm.virtualBackground.blurStrength,
    'image_path': norm.virtualBackground.imagePath,
    'edge_feather': norm.virtualBackground.edgeFeather
  };
  const beautyObj: Record<string, Object> = {
    'enabled': norm.beauty.enabled,
    'smooth': norm.beauty.smooth,
    'whiten': norm.beauty.whiten,
    'rosiness': norm.beauty.rosiness,
    'sharpen': norm.beauty.sharpen,
    'lut_strength': norm.beauty.lutStrength,
    'lut_id': norm.beauty.lutId,
    'backlight': norm.beauty.backlight ?? 0.0,
    'under_eye': norm.beauty.underEye ?? 0.0,
    'teeth_whiten': norm.beauty.teethWhiten ?? 0.0,
    'eye_brighten': norm.beauty.eyeBrighten ?? 0.0,
    'nasolabial': norm.beauty.nasolabial ?? 0.0
  };
  const reshapeObj: Record<string, Object> = {
    'enabled': norm.reshape.enabled,
    'max_faces': norm.reshape.maxFaces,
    'slim_face': norm.reshape.slimFace,
    'jaw_slim': norm.reshape.jawSlim,
    'chin_length': norm.reshape.chinLength,
    'eye_enlarge': norm.reshape.eyeEnlarge,
    'nose_slim': norm.reshape.noseSlim,
    'mouth_width': norm.reshape.mouthWidth,
    'forehead': norm.reshape.forehead,
    'brow_lift': norm.reshape.browLift
  };
  const extObj: Record<string, Object> = {
    'active_plugin_id': norm.externalPlugin.activePluginId,
    'active': norm.externalPlugin.active,
    'plugin_params': pluginParamsRec
  };
  const root: Record<string, Object> = {
    'schema_version': norm.schemaVersion,
    'virtual_background': vbObj,
    'beauty': beautyObj,
    'reshape': reshapeObj,
    'external_plugin': extObj
  };
  return JSON.stringify(root);
}

export function defaultVirtualBgPresets(): Array<VirtualBackgroundPresetUi> {
  return [
    {
      id: 'vb:off',
      title: 'Off',
      kind: VirtualBackgroundPresetKind.OFF,
      imagePath: '',
      pluginId: '',
      swatchStartHex: '#FF1E2634',
      swatchEndHex: '#FF283447',
      isCustom: false,
      available: true
    },
    {
      id: 'vb:blur',
      title: 'Blur',
      kind: VirtualBackgroundPresetKind.BLUR,
      imagePath: '',
      pluginId: '',
      swatchStartHex: '#FF24455E',
      swatchEndHex: '#FF3E6F8E',
      isCustom: false,
      available: true
    },
    {
      id: 'preset:studio_blue',
      title: 'Soft Studio',
      kind: VirtualBackgroundPresetKind.IMAGE,
      imagePath: 'preset://studio_blue',
      pluginId: '',
      swatchStartHex: '#FF234E70',
      swatchEndHex: '#FF4C86B5',
      isCustom: false,
      available: true
    },
    {
      id: 'preset:warm_office',
      title: 'Warm Office',
      kind: VirtualBackgroundPresetKind.IMAGE,
      imagePath: 'preset://warm_office',
      pluginId: '',
      swatchStartHex: '#FF6A4C3B',
      swatchEndHex: '#FFC28E6B',
      isCustom: false,
      available: true
    },
    {
      id: 'preset:mint_glass',
      title: 'Mint Glass',
      kind: VirtualBackgroundPresetKind.IMAGE,
      imagePath: 'preset://mint_glass',
      pluginId: '',
      swatchStartHex: '#FF1D5B4F',
      swatchEndHex: '#FF56AB91',
      isCustom: false,
      available: true
    }
  ];
}

export function createDefault3aDirective(): NativePlatform3aDirective {
  return {
    keepPlatformAec: true,
    disablePlatformNs: false,
    keepPlatformAgc: true
  };
}

function copyVideoEffectConfig(src: VideoEffectConfigUi): VideoEffectConfigUi {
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

function copyVirtualBgPreset(src: VirtualBackgroundPresetUi): VirtualBackgroundPresetUi {
  return {
    id: src.id,
    title: src.title,
    kind: src.kind,
    imagePath: src.imagePath,
    pluginId: src.pluginId,
    swatchStartHex: src.swatchStartHex,
    swatchEndHex: src.swatchEndHex,
    isCustom: src.isCustom,
    available: src.available
  };
}

function copyCatalogItem(src: PluginCatalogItemUi): PluginCatalogItemUi {
  return {
    pluginId: src.pluginId,
    version: src.version,
    moduleLabel: src.moduleLabel,
    capabilitiesMask: src.capabilitiesMask,
    isBuiltin: src.isBuiltin,
    isSignedVerified: src.isSignedVerified,
    active: src.active,
    e2eeBlocked: src.e2eeBlocked,
    supportsAudio: src.supportsAudio,
    supportsVideo: src.supportsVideo,
    supportsInference: src.supportsInference,
    isTrustedForE2ee: src.isTrustedForE2ee
  };
}

function copyAudioDiagnostics(src: AudioUplinkDiagnosticsUi | null): AudioUplinkDiagnosticsUi | null {
  if (src === null) {
    return null;
  }
  return {
    activeNsBackend: src.activeNsBackend,
    framesProcessed: src.framesProcessed,
    framesFailed: src.framesFailed,
    framesBypassed: src.framesBypassed,
    lockWaitP50Us: src.lockWaitP50Us,
    lockWaitP99Us: src.lockWaitP99Us,
    lockWaitMaxUs: src.lockWaitMaxUs,
    frameTimeP50Us: src.frameTimeP50Us,
    frameTimeP99Us: src.frameTimeP99Us,
    frameTimeMaxUs: src.frameTimeMaxUs,
    auxSinkP50Us: src.auxSinkP50Us,
    auxSinkP99Us: src.auxSinkP99Us,
    auxSinkMaxUs: src.auxSinkMaxUs,
    pluginErrors: src.pluginErrors,
    pluginFaulted: src.pluginFaulted
  };
}

export function copyMediaEffectsUiState(src: MediaEffectsUiState): MediaEffectsUiState {
  const presets: Array<VirtualBackgroundPresetUi> = [];
  for (let i: number = 0; i < src.virtualBgPresets.length; i++) {
    presets.push(copyVirtualBgPreset(src.virtualBgPresets[i]));
  }
  const catalog: Array<PluginCatalogItemUi> = [];
  for (let i: number = 0; i < src.catalog.length; i++) {
    catalog.push(copyCatalogItem(src.catalog[i]));
  }
  return {
    runtimeBound: src.runtimeBound,
    videoSourceAttached: src.videoSourceAttached,
    audioSourceBound: src.audioSourceBound,
    e2eeRequired: src.e2eeRequired,
    videoConfig: copyVideoEffectConfig(src.videoConfig),
    virtualBgPresets: presets,
    catalog: catalog,
    selectedSchemaPluginId: src.selectedSchemaPluginId,
    selectedSchemaJson: src.selectedSchemaJson,
    audioDenoiseMode: src.audioDenoiseMode,
    activeAudioPluginId: src.activeAudioPluginId,
    last3aDirective: {
      keepPlatformAec: src.last3aDirective.keepPlatformAec,
      disablePlatformNs: src.last3aDirective.disablePlatformNs,
      keepPlatformAgc: src.last3aDirective.keepPlatformAgc
    },
    audioDiagnostics: copyAudioDiagnostics(src.audioDiagnostics),
    lastImportedPackId: src.lastImportedPackId,
    e2eeBlockedPluginId: src.e2eeBlockedPluginId,
    lastActionStatus: src.lastActionStatus,
    lastActionMessage: src.lastActionMessage,
    lastActionError: src.lastActionError,
    videoDiagnosticsJson: src.videoDiagnosticsJson ?? '',
    videoDiagnostics: copyVideoEffectDiagnostics(src.videoDiagnostics)
  };
}

function parseArrayPropertyItem(rec: Record<string, Object>): EffectSchemaPropertyUi | null {
  const key: string = JsonFieldReader.str(rec, 'key').trim();
  const path: string = JsonFieldReader.str(rec, 'path', key).trim();
  if (key.length === 0 && path.length === 0) {
    return null;
  }
  const propType: string = JsonFieldReader.str(rec, 'type', 'string').trim().toLowerCase();
  const label: string = JsonFieldReader.str(rec, 'label', JsonFieldReader.str(rec, 'label_key', key));
  const defVal: Object | undefined = rec['default'];
  const defaultValue: string = defVal !== undefined && defVal !== null ? String(defVal) : '';
  const minVal: number = JsonFieldReader.num(rec, 'min', JsonFieldReader.num(rec, 'minimum', 0));
  const maxVal: number = JsonFieldReader.num(rec, 'max', JsonFieldReader.num(rec, 'maximum', 1));
  const stepVal: number = JsonFieldReader.num(rec, 'step', propType === 'int' ? 1 : 0.05);

  const options: Array<EffectSchemaOptionUi> = [];
  const rawOptions: Array<Object> = JsonFieldReader.arr(rec, 'options');
  for (let i: number = 0; i < rawOptions.length; i++) {
    const optRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawOptions[i]);
    if (optRec !== null) {
      const val: string = JsonFieldReader.str(optRec, 'value');
      const optLabel: string = JsonFieldReader.str(optRec, 'label', JsonFieldReader.str(optRec, 'label_key', val));
      options.push({ value: val, label: optLabel });
    } else {
      const s: string = String(rawOptions[i] ?? '').trim();
      if (s.length > 0) {
        options.push({ value: s, label: s });
      }
    }
  }
  if (options.length === 0) {
    const enumVals: Array<string> = JsonFieldReader.strList(rec, 'enum');
    for (let i: number = 0; i < enumVals.length; i++) {
      options.push({ value: enumVals[i], label: enumVals[i] });
    }
  }

  let visiblePath: string = '';
  let visibleEquals: string = '';
  const visObj: Record<string, Object> | null = JsonFieldReader.obj(rec, 'visible_when');
  if (visObj !== null) {
    visiblePath = JsonFieldReader.str(visObj, 'path');
    visibleEquals = JsonFieldReader.str(visObj, 'equals');
  }

  return {
    key: key.length > 0 ? key : path,
    path: path.length > 0 ? path : key,
    type: options.length > 0 && propType === 'string' ? 'enum' : propType,
    label: label,
    defaultValue: defaultValue,
    minValue: minVal,
    maxValue: maxVal,
    stepValue: stepVal > 0 ? stepVal : 0.05,
    options: options,
    visibleWhenPath: visiblePath,
    visibleWhenEquals: visibleEquals
  };
}

export function parseEffectSchemaGroups(schemaJson: string): Array<EffectSchemaGroupUi> {
  if (schemaJson.trim().length === 0) {
    return [];
  }
  const root: Record<string, Object> | null = JsonFieldReader.parseRecord(schemaJson);
  if (root === null) {
    const arr: Array<Object> = JsonFieldReader.parseArray(schemaJson);
    if (arr.length === 0) {
      return [];
    }
    const props: Array<EffectSchemaPropertyUi> = [];
    for (let i: number = 0; i < arr.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(arr[i]);
      if (rec !== null) {
        const parsed: EffectSchemaPropertyUi | null = parseArrayPropertyItem(rec);
        if (parsed !== null) {
          props.push(parsed);
        }
      }
    }
    return props.length > 0 ? [{ id: 'plugin', label: 'Parameters', properties: props }] : [];
  }

  const groupsRaw: Array<Object> = JsonFieldReader.arr(root, 'groups');
  if (groupsRaw.length > 0) {
    const groups: Array<EffectSchemaGroupUi> = [];
    for (let i: number = 0; i < groupsRaw.length; i++) {
      const grpRec: Record<string, Object> | null = JsonFieldReader.asRecord(groupsRaw[i]);
      if (grpRec === null) {
        continue;
      }
      const grpId: string = JsonFieldReader.str(grpRec, 'id', `group_${i}`);
      const grpLabel: string = JsonFieldReader.str(grpRec, 'label', JsonFieldReader.str(grpRec, 'label_key', grpId));
      const propsArr: Array<Object> = JsonFieldReader.arr(grpRec, 'properties');
      const props: Array<EffectSchemaPropertyUi> = [];
      for (let j: number = 0; j < propsArr.length; j++) {
        const pRec: Record<string, Object> | null = JsonFieldReader.asRecord(propsArr[j]);
        if (pRec !== null) {
          const parsed: EffectSchemaPropertyUi | null = parseArrayPropertyItem(pRec);
          if (parsed !== null) {
            props.push(parsed);
          }
        }
      }
      groups.push({ id: grpId, label: grpLabel, properties: props });
    }
    return groups;
  }

  // Handle standard JSON Schema object (`{ title, properties: { key: { type, ... } } }` or `properties: [...]`).
  const propsArr: Array<Object> = JsonFieldReader.arr(root, 'properties');
  if (propsArr.length > 0) {
    const props: Array<EffectSchemaPropertyUi> = [];
    for (let i: number = 0; i < propsArr.length; i++) {
      const pRec: Record<string, Object> | null = JsonFieldReader.asRecord(propsArr[i]);
      if (pRec !== null) {
        const parsed: EffectSchemaPropertyUi | null = parseArrayPropertyItem(pRec);
        if (parsed !== null) {
          props.push(parsed);
        }
      }
    }
    const title: string = JsonFieldReader.str(root, 'title', 'Plugin Parameters');
    return props.length > 0 ? [{ id: 'plugin', label: title, properties: props }] : [];
  }

  const propsObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'properties');
  if (propsObj !== null) {
    const keys: Array<string> = Object.keys(propsObj);
    const props: Array<EffectSchemaPropertyUi> = [];
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      const itemRec: Record<string, Object> | null = JsonFieldReader.obj(propsObj, k);
      if (itemRec === null) {
        continue;
      }
      const rawType: string = JsonFieldReader.str(itemRec, 'type', 'string').trim().toLowerCase();
      const mappedType: string = rawType === 'number' ? 'float' : (rawType === 'boolean' ? 'bool' : (rawType === 'integer' ? 'int' : rawType));
      const enumList: Array<string> = JsonFieldReader.strList(itemRec, 'enum');
      const opts: Array<EffectSchemaOptionUi> = [];
      for (let eIdx: number = 0; eIdx < enumList.length; eIdx++) {
        opts.push({ value: enumList[eIdx], label: enumList[eIdx] });
      }
      const defVal: Object | undefined = itemRec['default'];
      props.push({
        key: k,
        path: k,
        type: opts.length > 0 ? 'enum' : mappedType,
        label: JsonFieldReader.str(itemRec, 'title', JsonFieldReader.str(itemRec, 'label', k)),
        defaultValue: defVal !== undefined && defVal !== null ? String(defVal) : '',
        minValue: JsonFieldReader.num(itemRec, 'minimum', JsonFieldReader.num(itemRec, 'min', 0)),
        maxValue: JsonFieldReader.num(itemRec, 'maximum', JsonFieldReader.num(itemRec, 'max', 1)),
        stepValue: JsonFieldReader.num(itemRec, 'step', mappedType === 'int' ? 1 : 0.05),
        options: opts,
        visibleWhenPath: '',
        visibleWhenEquals: ''
      });
    }
    const title: string = JsonFieldReader.str(root, 'title', 'Plugin Parameters');
    return props.length > 0 ? [{ id: 'plugin', label: title, properties: props }] : [];
  }

  return [];
}

function createInitialMediaEffectsUiState(): MediaEffectsUiState {
  return {
    runtimeBound: false,
    videoSourceAttached: false,
    audioSourceBound: false,
    e2eeRequired: false,
    videoConfig: createDefaultVideoEffectConfig(),
    virtualBgPresets: defaultVirtualBgPresets(),
    catalog: [],
    selectedSchemaPluginId: '',
    selectedSchemaJson: '',
    audioDenoiseMode: AudioDenoiseModeUi.GTCRN,
    activeAudioPluginId: BUILTIN_AUDIO_DENOISE_PLUGIN_ID,
    last3aDirective: createDefault3aDirective(),
    audioDiagnostics: null,
    lastImportedPackId: '',
    e2eeBlockedPluginId: '',
    lastActionStatus: KERNEL_STATUS_OK,
    lastActionMessage: '',
    lastActionError: false,
    videoDiagnosticsJson: '',
    videoDiagnostics: null
  };
}

/**
 * Single-source-of-truth HarmonyOS controller driving MediaEffectNativeBridge
 * (C++ cohavora_kernel_c / cohavora_media_effect_c / PluginHost / VideoEffectController / AudioSource).
 * All effect/denoise state transitions and normalization stay inside native C++ core.
 */
export class MediaEffectsController {
  private generation: number = 0;
  private runtimeBoundFlag: boolean = false;
  private attachedVideoSourceHandle: number = 0;
  private boundAudioSourceHandle: number = 0;
  private state: MediaEffectsUiState = createInitialMediaEffectsUiState();
  private listeners: Array<MediaEffectsControllerListener> = [];
  private bgDecodeGeneration: number = 0;
  private packDownloadHandlerRegistered: boolean = false;
  private activePackDownloads: Map<number, http.HttpRequest> = new Map<number, http.HttpRequest>();

  public addListener(listener: MediaEffectsControllerListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public removeListener(listener: MediaEffectsControllerListener): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public getState(): MediaEffectsUiState {
    return copyMediaEffectsUiState(this.state);
  }

  public bindRuntime(e2eeRequired: boolean = false, packDirPath: string = ''): boolean {
    this.generation += 1;
    this.runtimeBoundFlag = true;
    this.state.runtimeBound = true;
    this.state.e2eeRequired = e2eeRequired;
    this.state.e2eeBlockedPluginId = '';
    this.state.lastActionError = false;
    this.state.lastActionMessage = '';
    try {
      MediaEffectNativeBridge.setE2eeRequired(e2eeRequired);
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'bindRuntime.setE2eeRequired', err as Object);
    }

    if (packDirPath.trim().length > 0) {
      this.registerPackDir(packDirPath);
    }
    this.syncVideoConfigFromNative();
    this.refreshCatalog();
    this.notifyStateChanged();
    return true;
  }

  public setE2eeRequired(required: boolean): void {
    this.state.e2eeRequired = required;
    for (let i: number = 0; i < this.state.catalog.length; i++) {
      const entry: PluginCatalogItemUi = this.state.catalog[i];
      entry.e2eeBlocked = required && !entry.isTrustedForE2ee;
    }
    if (!required) {
      this.state.e2eeBlockedPluginId = '';
    }

    if (this.runtimeBoundFlag) {
      try {
        MediaEffectNativeBridge.setE2eeRequired(required);
      } catch (err) {
        CohavoraLogger.warn(ME_LOG_TAG, 'setE2eeRequired.syncNative', err as Object);
      }
    }

    if (this.runtimeBoundFlag && required) {
      let blockedActivePluginId: string = '';
      for (let i: number = 0; i < this.state.catalog.length; i++) {
        const entry: PluginCatalogItemUi = this.state.catalog[i];
        if (entry.active && !entry.isTrustedForE2ee) {
          blockedActivePluginId = entry.pluginId;
          break;
        }
      }
      if (blockedActivePluginId.length > 0) {
        try {
          MediaEffectNativeBridge.setPluginActive(blockedActivePluginId, false, true);
        } catch (err) {
          CohavoraLogger.warn(ME_LOG_TAG, 'setE2eeRequired.deactivateUntrusted', err as Object);
        }
        this.state.e2eeBlockedPluginId = blockedActivePluginId;
        this.refreshCatalogInternal();
        this.syncVideoConfigInternal();
      }
    }
    this.notifyStateChanged();
  }

  public attachVideoSource(videoSourceHandle: number): boolean {
    if (!this.runtimeBoundFlag || videoSourceHandle <= 0) {
      return false;
    }
    try {
      MediaEffectNativeBridge.attachVideoEffectSource(videoSourceHandle);
      this.attachedVideoSourceHandle = videoSourceHandle;
      this.state.videoSourceAttached = true;
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.recordNativeError(err, 'attachVideoEffectSource failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public detachVideoSource(videoSourceHandle: number = 0): boolean {
    const target: number = videoSourceHandle > 0 ? videoSourceHandle : this.attachedVideoSourceHandle;
    if (!this.runtimeBoundFlag || target <= 0) {
      return false;
    }
    try {
      MediaEffectNativeBridge.detachVideoEffectSource(target);
      if (this.attachedVideoSourceHandle === target) {
        this.attachedVideoSourceHandle = 0;
      }
      this.state.videoSourceAttached = false;
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return true;
    } catch (err) {
      if (this.attachedVideoSourceHandle === target) {
        this.attachedVideoSourceHandle = 0;
      }
      this.state.videoSourceAttached = false;
      this.recordNativeError(err, 'detachVideoEffectSource failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public bindAudioSource(audioSourceHandle: number, applyCurrentMode: boolean = true): boolean {
    if (audioSourceHandle <= 0) {
      return false;
    }
    this.boundAudioSourceHandle = audioSourceHandle;
    this.state.audioSourceBound = true;
    if (applyCurrentMode) {
      return this.setAudioDenoiseMode(this.state.audioDenoiseMode, this.state.activeAudioPluginId);
    }
    this.refresh3aDirectiveInternal(audioSourceHandle);
    this.refreshAudioDiagnosticsInternal(audioSourceHandle);
    this.notifyStateChanged();
    return true;
  }

  public unbindAudioSource(): void {
    this.boundAudioSourceHandle = 0;
    this.state.audioSourceBound = false;
    this.state.audioDiagnostics = null;
    this.state.last3aDirective = createDefault3aDirective();
    this.notifyStateChanged();
  }

  public registerPackDir(dirPath: string): boolean {
    if (!this.runtimeBoundFlag || dirPath.trim().length === 0) {
      return false;
    }
    try {
      MediaEffectNativeBridge.registerPackDir(dirPath.trim());
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.refreshCatalogInternal();
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.recordNativeError(err, 'registerPackDir failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public importChvpack(
    chvpackPath: string,
    requireE2eeSignature: boolean = this.state.e2eeRequired
  ): string {
    if (!this.runtimeBoundFlag || chvpackPath.trim().length === 0) {
      this.state.lastActionStatus = KERNEL_STATUS_INVALID_STATE;
      this.state.lastActionError = true;
      this.state.lastActionMessage = 'Runtime not bound or invalid pack path';
      this.notifyStateChanged();
      return '';
    }
    try {
      const packId: string = MediaEffectNativeBridge.importChvpack(
        chvpackPath.trim(),
        requireE2eeSignature
      );
      this.state.lastImportedPackId = packId;
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.state.lastActionMessage = packId;
      this.refreshCatalogInternal();
      this.notifyStateChanged();
      return packId;
    } catch (err) {
      const status: number = this.extractStatus(err, requireE2eeSignature ? KERNEL_STATUS_E2EE_FAILED : KERNEL_STATUS_INVALID_ARGUMENT);
      this.state.lastActionStatus = status;
      this.state.lastActionError = true;
      this.state.lastActionMessage = status === KERNEL_STATUS_E2EE_FAILED
        ? 'Pack signature verification failed for E2EE meeting'
        : 'Failed to import .chvpack';
      this.notifyStateChanged();
      return '';
    }
  }

  public refreshCatalog(): Array<PluginCatalogItemUi> {
    if (!this.runtimeBoundFlag) {
      return [];
    }
    const items: Array<PluginCatalogItemUi> = this.refreshCatalogInternal();
    this.notifyStateChanged();
    return items;
  }

  public loadSchema(pluginId: string = BUILTIN_VIDEO_EFFECT_SCHEMA_ID): string {
    const target: string = pluginId.trim();
    if (!this.runtimeBoundFlag || target.length === 0) {
      return '';
    }
    try {
      const schemaJson: string = MediaEffectNativeBridge.getSchemaJson(target);
      this.state.selectedSchemaPluginId = target;
      this.state.selectedSchemaJson = schemaJson;
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return schemaJson;
    } catch (err) {
      this.recordNativeError(err, `getSchemaJson failed for ${target}`);
      this.notifyStateChanged();
      return '';
    }
  }

  public setPluginActive(pluginId: string, active: boolean): number {
    const cleanId: string = pluginId.trim();
    if (!this.runtimeBoundFlag || cleanId.length === 0) {
      return KERNEL_STATUS_INVALID_STATE;
    }
    const e2eeReq: boolean = this.state.e2eeRequired;
    try {
      MediaEffectNativeBridge.setPluginActive(cleanId, active, e2eeReq);
      this.state.e2eeBlockedPluginId = '';
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.state.lastActionMessage = '';
      this.refreshCatalogInternal();
      this.syncVideoConfigInternal();
      if (active) {
        try {
          const schema: string = MediaEffectNativeBridge.getSchemaJson(cleanId);
          this.state.selectedSchemaPluginId = cleanId;
          this.state.selectedSchemaJson = schema;
        } catch (err) {
          CohavoraLogger.debug(ME_LOG_TAG, 'setPluginActive.getSchema', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      this.notifyStateChanged();
      return KERNEL_STATUS_OK;
    } catch (err) {
      const st: number = this.extractStatus(err, KERNEL_STATUS_INVALID_STATE);
      if (st === KERNEL_STATUS_E2EE_FAILED) {
        this.state.e2eeBlockedPluginId = cleanId;
        this.state.lastActionStatus = st;
        this.state.lastActionError = true;
        this.state.lastActionMessage = `Unsigned plugin blocked in E2EE-required meeting: ${cleanId}`;
        this.refreshCatalogInternal();
      } else {
        this.state.lastActionStatus = st;
        this.state.lastActionError = true;
        this.state.lastActionMessage = `Plugin operation failed (${st})`;
      }
      this.notifyStateChanged();
      return st;
    }
  }

  public syncVideoConfigFromNative(): VideoEffectConfigUi | null {
    if (!this.runtimeBoundFlag) {
      return null;
    }
    const parsed: VideoEffectConfigUi | null = this.syncVideoConfigInternal();
    this.notifyStateChanged();
    return parsed;
  }

  public setVideoEffectConfig(config: VideoEffectConfigUi): boolean {
    const prevBeauty: SkinBeautyConfigUi = this.state.videoConfig.beauty;
    const merged: VideoEffectConfigUi = {
      schemaVersion: config.schemaVersion,
      virtualBackground: config.virtualBackground,
      beauty: {
        enabled: config.beauty.enabled,
        smooth: config.beauty.smooth,
        whiten: config.beauty.whiten,
        rosiness: config.beauty.rosiness,
        sharpen: config.beauty.sharpen,
        lutStrength: config.beauty.lutStrength,
        lutId: config.beauty.lutId,
        backlight: config.beauty.backlight !== undefined ? config.beauty.backlight : (prevBeauty.backlight ?? 0.0),
        underEye: config.beauty.underEye !== undefined ? config.beauty.underEye : (prevBeauty.underEye ?? 0.0),
        teethWhiten: config.beauty.teethWhiten !== undefined ? config.beauty.teethWhiten : (prevBeauty.teethWhiten ?? 0.0),
        eyeBrighten: config.beauty.eyeBrighten !== undefined ? config.beauty.eyeBrighten : (prevBeauty.eyeBrighten ?? 0.0),
        nasolabial: config.beauty.nasolabial !== undefined ? config.beauty.nasolabial : (prevBeauty.nasolabial ?? 0.0)
      },
      reshape: config.reshape,
      externalPlugin: config.externalPlugin
    };
    const normalized: VideoEffectConfigUi = normalizeVideoEffectConfig(merged);
    if (!this.runtimeBoundFlag) {
      this.state.videoConfig = normalized;
      this.notifyStateChanged();
      return false;
    }
    try {
      MediaEffectNativeBridge.setVideoEffectConfigJson(videoEffectConfigToJson(normalized));
      const synced: VideoEffectConfigUi | null = this.syncVideoConfigInternal();
      this.state.videoConfig = synced !== null ? synced : normalized;
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.recordNativeError(err, 'setVideoEffectConfigJson failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public configureVisionPackDownload(
    packId: string,
    downloadUrl: string,
    destChvpackPath: string
  ): boolean {
    if (!this.runtimeBoundFlag || destChvpackPath.trim().length === 0) {
      return false;
    }
    try {
      this.ensurePackDownloadHandlerRegistered();
      const cleanPid: string = packId.trim().length > 0 ? packId.trim() : BUILTIN_VISION_EFFECT_PACK_ID;
      MediaEffectNativeBridge.configurePackDownload(cleanPid, downloadUrl.trim(), destChvpackPath.trim());
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.recordNativeError(err, 'configurePackDownload failed');
      this.notifyStateChanged();
      return false;
    }
  }

  private ensurePackDownloadHandlerRegistered(): void {
    if (this.packDownloadHandlerRegistered) {
      return;
    }
    MediaEffectNativeBridge.setPackDownloadHandler(
      (requestId: number, downloadUrl: string, destPath: string): void => {
        this.runPackDownloadBridgeAsync(requestId, downloadUrl, destPath).catch((err: Object) => {
          CohavoraLogger.warn(ME_LOG_TAG, 'packDownloadBridge', err);
        });
      }
    );
    this.packDownloadHandlerRegistered = true;
  }

  private clearPackDownloadHandler(): void {
    this.activePackDownloads.forEach((req: http.HttpRequest) => {
      try {
        req.destroy();
      } catch (_destroyErr) {
      }
    });
    this.activePackDownloads.clear();
    if (!this.packDownloadHandlerRegistered) {
      return;
    }
    this.packDownloadHandlerRegistered = false;
    try {
      MediaEffectNativeBridge.setPackDownloadHandler(null);
    } catch (err) {
      CohavoraLogger.debug(ME_LOG_TAG, 'clearPackDownloadHandler', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private static validateHttpsPackUrl(rawUrl: string): string {
    const trimmed: string = rawUrl.trim();
    if (trimmed.length === 0 || trimmed.length > MAX_PACK_URL_LEN || trimmed.indexOf('\\') >= 0) {
      throw new Error('Invalid pack download URL');
    }
    for (let i: number = 0; i < trimmed.length; i++) {
      const code: number = trimmed.charCodeAt(i);
      if (code <= 0x20 || code === 0x7f) {
        throw new Error('Pack download URL contains invalid characters');
      }
    }
    if (!trimmed.toLowerCase().startsWith('https://')) {
      throw new Error('Pack download URL must use HTTPS');
    }
    const slashIdx: number = trimmed.indexOf('/', 8);
    const queryIdx: number = trimmed.indexOf('?', 8);
    const hashIdx: number = trimmed.indexOf('#', 8);
    let endIdx: number = trimmed.length;
    if (slashIdx >= 0 && slashIdx < endIdx) endIdx = slashIdx;
    if (queryIdx >= 0 && queryIdx < endIdx) endIdx = queryIdx;
    if (hashIdx >= 0 && hashIdx < endIdx) endIdx = hashIdx;
    const authority: string = trimmed.substring(8, endIdx);
    if (authority.length === 0 || authority.indexOf('@') >= 0) {
      throw new Error('Pack download URL authority is invalid');
    }
    return trimmed;
  }

  private static resolveHttpsRedirect(currentUrl: string, rawLocation: string): string {
    const loc: string = rawLocation.trim();
    if (loc.length === 0 || loc.indexOf('\\') >= 0) {
      throw new Error('Invalid redirect Location header');
    }
    const lower: string = loc.toLowerCase();
    if (lower.startsWith('http://')) {
      throw new Error('Blocked HTTPS->HTTP redirect during pack download');
    }
    if (lower.startsWith('https://')) {
      return MediaEffectsController.validateHttpsPackUrl(loc);
    }
    if (loc.startsWith('/') && !loc.startsWith('//')) {
      const slashIdx: number = currentUrl.indexOf('/', 8);
      const origin: string = slashIdx >= 0 ? currentUrl.substring(0, slashIdx) : currentUrl;
      return MediaEffectsController.validateHttpsPackUrl(`${origin}${loc}`);
    }
    throw new Error('Blocked non-HTTPS redirect during pack download');
  }

  private static parsePackResponseHeaders(headersObj: Object): Record<string, Object> | null {
    const direct: Record<string, Object> | null = JsonFieldReader.asRecord(headersObj);
    if (direct !== null) {
      return direct;
    }
    if (typeof headersObj === 'string') {
      return JsonFieldReader.parseRecord(headersObj);
    }
    return null;
  }

  private static lookupHeaderLower(rec: Record<string, Object>, keyLower: string): string {
    const keys: Array<string> = Object.keys(rec);
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      if (k.toLowerCase() === keyLower) {
        const v: Object | undefined = rec[k];
        return v !== undefined && v !== null ? String(v).trim() : '';
      }
    }
    return '';
  }

  private static extractPackHeaderStatus(rec: Record<string, Object>): number {
    const statusVal: string = MediaEffectsController.lookupHeaderLower(rec, ':status');
    if (statusVal.length > 0) {
      const n: number = Number(statusVal);
      if (Number.isInteger(n) && n >= 100 && n <= 599) {
        return n;
      }
    }
    const line: string = MediaEffectsController.lookupHeaderLower(rec, 'status-line');
    const match: RegExpMatchArray | null = line.match(/^HTTP\/[0-9.]+\s+([0-9]{3})\b/i);
    if (match !== null && match.length >= 2) {
      const parsed: number = Number(match[1]);
      if (Number.isInteger(parsed) && parsed >= 100 && parsed <= 599) {
        return parsed;
      }
    }
    return 0;
  }

  private async runPackDownloadBridgeAsync(
    requestId: number,
    initialUrl: string,
    destPath: string
  ): Promise<void> {
    let ok: boolean = false;
    let errMsg: string = '';
    const tmpPath: string = `${destPath}.${requestId}.${Date.now()}.tmp`;
    let outFd: number = -1;
    let outOpened: boolean = false;
    const cleanupTmp = (): void => {
      if (outFd >= 0) {
        try {
          fileIo.closeSync(outFd);
        } catch (_cErr) {
        }
        outFd = -1;
      }
      if (outOpened) {
        outOpened = false;
        try {
          if (fileIo.accessSync(tmpPath)) {
            fileIo.unlinkSync(tmpPath);
          }
        } catch (_uErr) {
        }
      }
    };

    try {
      const cleanDest: string = destPath.trim();
      if (cleanDest.length === 0) {
        throw new Error('Empty pack destination path');
      }
      const lastSlash: number = cleanDest.lastIndexOf('/');
      if (lastSlash > 0) {
        const parentDir: string = cleanDest.substring(0, lastSlash);
        try {
          if (!fileIo.accessSync(parentDir)) {
            fileIo.mkdirSync(parentDir, true);
          }
        } catch (_mkErr) {
        }
      }

      let currentUrl: string = MediaEffectsController.validateHttpsPackUrl(initialUrl);
      for (let hop: number = 0; hop <= MAX_PACK_DOWNLOAD_REDIRECTS; hop++) {
        if (!this.runtimeBoundFlag || MediaEffectNativeBridge.isPackDownloadCancelled(requestId)) {
          throw new Error('Pack download cancelled');
        }
        const req: http.HttpRequest = http.createHttp();
        this.activePackDownloads.set(requestId, req);

        let cancelled: boolean = false;
        let sizeExceeded: boolean = false;
        let redirectError: string = '';
        let nextRedirectUrl: string = '';
        let totalBytes: number = 0;
        let headerStatus: number = 0;
        let writeErr: string = '';

        const cancelTimer: number = setInterval((): void => {
          if (!this.runtimeBoundFlag || MediaEffectNativeBridge.isPackDownloadCancelled(requestId)) {
            cancelled = true;
            try {
              req.destroy();
            } catch (_dErr) {
            }
          }
        }, 100);

        const onHeadersReceive = (headersObj: Object): void => {
          const rec: Record<string, Object> | null = MediaEffectsController.parsePackResponseHeaders(headersObj);
          if (rec === null) {
            return;
          }
          headerStatus = MediaEffectsController.extractPackHeaderStatus(rec);
          const location: string = MediaEffectsController.lookupHeaderLower(rec, 'location');
          if (location.length > 0 || (headerStatus >= 300 && headerStatus < 400)) {
            try {
              nextRedirectUrl = MediaEffectsController.resolveHttpsRedirect(currentUrl, location);
            } catch (rErr) {
              redirectError = rErr instanceof Error ? rErr.message : String(rErr);
            }
            try {
              req.destroy();
            } catch (_rDestroyErr) {
            }
            return;
          }
          const contentLenRaw: string = MediaEffectsController.lookupHeaderLower(rec, 'content-length');
          if (contentLenRaw.length > 0) {
            const declaredLen: number = Number(contentLenRaw);
            if (Number.isFinite(declaredLen) && declaredLen > MAX_PACK_DOWNLOAD_BYTES) {
              sizeExceeded = true;
              try {
                req.destroy();
              } catch (_sDestroyErr) {
              }
            }
          }
        };

        const onDataReceive = (chunk: ArrayBuffer): void => {
          if (cancelled || sizeExceeded || redirectError.length > 0 || nextRedirectUrl.length > 0 || writeErr.length > 0) {
            return;
          }
          if (!this.runtimeBoundFlag || MediaEffectNativeBridge.isPackDownloadCancelled(requestId)) {
            cancelled = true;
            try {
              req.destroy();
            } catch (_cdErr) {
            }
            return;
          }
          if (headerStatus >= 300 && headerStatus < 400) {
            return;
          }
          if (chunk.byteLength === 0) {
            return;
          }
          if (totalBytes + chunk.byteLength > MAX_PACK_DOWNLOAD_BYTES) {
            sizeExceeded = true;
            try {
              req.destroy();
            } catch (_szErr) {
            }
            return;
          }
          try {
            if (outFd < 0) {
              const f: fileIo.File = fileIo.openSync(
                tmpPath,
                fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
              );
              outFd = f.fd;
              outOpened = true;
            }
            fileIo.writeSync(outFd, chunk);
            totalBytes += chunk.byteLength;
          } catch (wErr) {
            writeErr = wErr instanceof Error ? wErr.message : String(wErr);
            try {
              req.destroy();
            } catch (_wdErr) {
            }
          }
        };

        const opts: http.HttpRequestOptions = {
          method: http.RequestMethod.GET,
          expectDataType: http.HttpDataType.ARRAY_BUFFER,
          usingCache: false,
          usingProxy: false,
          connectTimeout: 15000,
          readTimeout: 60000,
          maxLimit: MAX_PACK_DOWNLOAD_BYTES
        };
        if (deviceInfo.sdkApiVersion >= 23) {
          opts.maxRedirects = 0;
        }

        req.on('headersReceive', onHeadersReceive);
        req.on('dataReceive', onDataReceive);

        let responseCode: number = 0;
        let requestErr: Error | null = null;
        try {
          responseCode = await req.requestInStream(currentUrl, opts);
        } catch (rErr) {
          requestErr = rErr instanceof Error ? rErr : new Error(String(rErr));
        } finally {
          clearInterval(cancelTimer);
          try {
            req.off('headersReceive', onHeadersReceive);
          } catch (_ohErr) {
          }
          try {
            req.off('dataReceive', onDataReceive);
          } catch (_odErr) {
          }
          if (this.activePackDownloads.get(requestId) === req) {
            this.activePackDownloads.delete(requestId);
          }
          try {
            req.destroy();
          } catch (_fdErr) {
          }
        }

        if (cancelled || !this.runtimeBoundFlag || MediaEffectNativeBridge.isPackDownloadCancelled(requestId)) {
          throw new Error('Pack download cancelled');
        }
        if (redirectError.length > 0) {
          throw new Error(redirectError);
        }
        if (nextRedirectUrl.length > 0) {
          cleanupTmp();
          if (hop >= MAX_PACK_DOWNLOAD_REDIRECTS) {
            throw new Error('Too many HTTPS redirects during pack download');
          }
          currentUrl = nextRedirectUrl;
          continue;
        }
        if (sizeExceeded) {
          throw new Error('Pack download exceeded 32 MiB limit');
        }
        if (writeErr.length > 0) {
          throw new Error(`Pack write failed: ${writeErr}`);
        }
        if (requestErr !== null) {
          throw requestErr;
        }
        if (responseCode >= 300 && responseCode < 400) {
          throw new Error(`Blocked unverified HTTP redirect (${responseCode})`);
        }
        if (responseCode < 200 || responseCode >= 300) {
          throw new Error(`Pack download HTTP ${responseCode}`);
        }
        if (outFd < 0 || totalBytes <= 0) {
          throw new Error('Pack download returned empty body');
        }
        fileIo.fsyncSync(outFd);
        fileIo.closeSync(outFd);
        outFd = -1;
        fileIo.renameSync(tmpPath, cleanDest);
        outOpened = false;
        ok = true;
        return;
      }
      throw new Error('Too many HTTPS redirects during pack download');
    } catch (err) {
      cleanupTmp();
      ok = false;
      errMsg = err instanceof Error ? err.message : String(err);
    } finally {
      if (!ok) {
        cleanupTmp();
      }
      try {
        MediaEffectNativeBridge.completePackDownload(requestId, ok, errMsg);
      } catch (cErr) {
        CohavoraLogger.debug(ME_LOG_TAG, 'completePackDownload', CohavoraLogger.formatSafeError(cErr as Object));
      }
    }
  }

  public triggerVisionPackDownload(packId: string = BUILTIN_VISION_EFFECT_PACK_ID): boolean {
    if (!this.runtimeBoundFlag) {
      return false;
    }
    try {
      const cleanPid: string = packId.trim().length > 0 ? packId.trim() : BUILTIN_VISION_EFFECT_PACK_ID;
      MediaEffectNativeBridge.triggerPackDownload(cleanPid);
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.recordNativeError(err, 'triggerPackDownload failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public setCustomBackgroundRgba(
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number = 0,
    sourceKey: string = ''
  ): boolean {
    if (!this.runtimeBoundFlag) {
      return false;
    }
    try {
      const effW: number = rgba === null ? 0 : width;
      const effH: number = rgba === null ? 0 : height;
      const effStride: number = rgba === null ? 0 : (strideBytes > 0 ? strideBytes : effW * 4);
      MediaEffectNativeBridge.setVideoEffectBackgroundRgba(rgba, effW, effH, effStride, sourceKey);
      return true;
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'setCustomBackgroundRgba', err as Object);
      return false;
    }
  }

  public setCustomLutRgba(
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number = 0
  ): boolean {
    if (!this.runtimeBoundFlag) {
      return false;
    }
    try {
      const effW: number = rgba === null ? 0 : width;
      const effH: number = rgba === null ? 0 : height;
      const effStride: number = rgba === null ? 0 : (strideBytes > 0 ? strideBytes : effW * 4);
      MediaEffectNativeBridge.setVideoEffectLutRgba(rgba, effW, effH, effStride);
      return true;
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'setCustomLutRgba', err as Object);
      return false;
    }
  }

  public getVideoEffectDiagnosticsJson(): string {
    if (!this.runtimeBoundFlag) {
      return '';
    }
    try {
      const json: string = MediaEffectNativeBridge.getVideoEffectDiagnosticsJson();
      this.state.videoDiagnosticsJson = json;
      this.state.videoDiagnostics = parseVideoEffectDiagnosticsJson(json);
      this.notifyStateChanged();
      return json;
    } catch (err) {
      CohavoraLogger.debug(ME_LOG_TAG, 'getVideoEffectDiagnosticsJson', CohavoraLogger.formatSafeError(err as Object));
      return '';
    }
  }

  public selectVirtualBackgroundPreset(preset: VirtualBackgroundPresetUi): boolean {
    const next: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    if (preset.kind === VirtualBackgroundPresetKind.OFF) {
      this.bgDecodeGeneration += 1;
      this.setCustomBackgroundRgba(null, 0, 0, 0, '');
      next.virtualBackground.mode = VirtualBackgroundModeUi.OFF;
      return this.setVideoEffectConfig(next);
    }
    if (preset.kind === VirtualBackgroundPresetKind.BLUR) {
      this.bgDecodeGeneration += 1;
      this.setCustomBackgroundRgba(null, 0, 0, 0, '');
      next.virtualBackground.mode = VirtualBackgroundModeUi.BLUR;
      return this.setVideoEffectConfig(next);
    }
    if (preset.kind === VirtualBackgroundPresetKind.IMAGE) {
      const cleanImg: string = preset.imagePath.trim();
      this.bgDecodeGeneration += 1;
      const decodeGen: number = this.bgDecodeGeneration;
      if (cleanImg.length === 0 || cleanImg.startsWith('preset://')) {
        this.setCustomBackgroundRgba(null, 0, 0, 0, '');
      }
      next.virtualBackground.mode = VirtualBackgroundModeUi.IMAGE;
      next.virtualBackground.imagePath = cleanImg;
      const ok: boolean = this.setVideoEffectConfig(next);
      if (ok && cleanImg.length > 0 && !cleanImg.startsWith('preset://')) {
        void this.decodeAndUploadCustomBackgroundAsync(cleanImg, decodeGen);
      }
      return ok;
    }
    this.bgDecodeGeneration += 1;
    this.setCustomBackgroundRgba(null, 0, 0, 0, '');
    const targetPlugin: string = preset.pluginId.trim().length > 0
      ? preset.pluginId.trim()
      : next.externalPlugin.activePluginId;
    if (targetPlugin.length > 0) {
      const actSt: number = this.setPluginActive(targetPlugin, true);
      if (actSt !== KERNEL_STATUS_OK) {
        return false;
      }
    }
    const refreshed: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    refreshed.virtualBackground.mode = VirtualBackgroundModeUi.PLUGIN;
    refreshed.externalPlugin.activePluginId = targetPlugin;
    refreshed.externalPlugin.active = targetPlugin.length > 0;
    return this.setVideoEffectConfig(refreshed);
  }

  public addCustomVirtualBackground(imagePath: string, title: string = ''): VirtualBackgroundPresetUi | null {
    const cleanPath: string = imagePath.trim();
    if (cleanPath.length === 0) {
      return null;
    }
    const id: string = `custom:${cleanPath}`;
    const trimmedTitle: string = title.trim();
    const slashParts: Array<string> = cleanPath.replace(/\\/g, '/').split('/');
    const baseName: string = slashParts.length > 0 ? slashParts[slashParts.length - 1] : '';
    const displayTitle: string = trimmedTitle.length > 0
      ? trimmedTitle
      : (baseName.length > 0 ? baseName : 'Custom');
    const preset: VirtualBackgroundPresetUi = {
      id: id,
      title: displayTitle,
      kind: VirtualBackgroundPresetKind.IMAGE,
      imagePath: cleanPath,
      pluginId: '',
      swatchStartHex: '#FF28415C',
      swatchEndHex: '#FF426A94',
      isCustom: true,
      available: true
    };
    const filtered: Array<VirtualBackgroundPresetUi> = [];
    for (let i: number = 0; i < this.state.virtualBgPresets.length; i++) {
      if (this.state.virtualBgPresets[i].id !== id) {
        filtered.push(this.state.virtualBgPresets[i]);
      }
    }
    filtered.push(preset);
    this.state.virtualBgPresets = filtered;
    this.selectVirtualBackgroundPreset(preset);
    return preset;
  }

  public removeCustomVirtualBackground(presetId: string): void {
    let target: VirtualBackgroundPresetUi | null = null;
    const kept: Array<VirtualBackgroundPresetUi> = [];
    for (let i: number = 0; i < this.state.virtualBgPresets.length; i++) {
      const p: VirtualBackgroundPresetUi = this.state.virtualBgPresets[i];
      if (p.id === presetId && p.isCustom) {
        target = p;
      } else {
        kept.push(p);
      }
    }
    if (target === null) {
      return;
    }
    this.state.virtualBgPresets = kept;
    if (
      this.state.videoConfig.virtualBackground.mode === VirtualBackgroundModeUi.IMAGE &&
      this.state.videoConfig.virtualBackground.imagePath === target.imagePath
    ) {
      this.setCustomBackgroundRgba(null, 0, 0, 0, '');
      const next: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
      next.virtualBackground.mode = VirtualBackgroundModeUi.OFF;
      next.virtualBackground.imagePath = '';
      this.setVideoEffectConfig(next);
    } else {
      this.notifyStateChanged();
    }
  }

  public resetBeauty(): boolean {
    this.setCustomLutRgba(null, 0, 0, 0);
    const next: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    next.beauty = createDefaultSkinBeautyConfig();
    return this.setVideoEffectConfig(next);
  }

  public resetReshape(): boolean {
    const next: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    next.reshape = createDefaultFaceReshapeConfig();
    return this.setVideoEffectConfig(next);
  }

  public resetAllVideoEffects(): boolean {
    this.setCustomBackgroundRgba(null, 0, 0, 0, '');
    this.setCustomLutRgba(null, 0, 0, 0);
    return this.setVideoEffectConfig(createDefaultVideoEffectConfig());
  }

  public updateExternalPluginParamsJson(pluginId: string, paramsJson: string): boolean {
    const parsedObj: Record<string, Object> | null = JsonFieldReader.parseRecord(paramsJson);
    if (parsedObj === null) {
      return false;
    }
    const cleanJson: string = JSON.stringify(parsedObj);
    const targetPlugin: string = pluginId.trim().length > 0
      ? pluginId.trim()
      : this.state.videoConfig.externalPlugin.activePluginId;

    if (targetPlugin === BUILTIN_VIDEO_EFFECT_SCHEMA_ID) {
      if (!this.runtimeBoundFlag) {
        return false;
      }
      try {
        MediaEffectNativeBridge.setVideoEffectConfigJson(cleanJson);
        this.syncVideoConfigInternal();
        this.state.lastActionStatus = KERNEL_STATUS_OK;
        this.state.lastActionError = false;
        this.notifyStateChanged();
        return true;
      } catch (err) {
        this.recordNativeError(err, 'setVideoEffectConfigJson failed');
        this.notifyStateChanged();
        return false;
      }
    }

    let isAudioOnlyPlugin: boolean = targetPlugin === this.state.activeAudioPluginId;
    if (!isAudioOnlyPlugin) {
      for (let i: number = 0; i < this.state.catalog.length; i++) {
        const entry: PluginCatalogItemUi = this.state.catalog[i];
        if (entry.pluginId === targetPlugin && entry.supportsAudio && !entry.supportsVideo) {
          isAudioOnlyPlugin = true;
          break;
        }
      }
    }
    if (isAudioOnlyPlugin) {
      return this.setAudioDenoiseMode(AudioDenoiseModeUi.PLUGIN, targetPlugin, cleanJson);
    }

    const next: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    if (targetPlugin.length > 0) {
      next.externalPlugin.activePluginId = targetPlugin;
    }
    next.externalPlugin.pluginParamsJson = cleanJson;
    return this.setVideoEffectConfig(next);
  }

  public setAudioDenoiseMode(
    mode: AudioDenoiseModeUi,
    pluginId: string = '',
    optionsJson: string = '{}'
  ): boolean {
    let resolvedPluginId: string = '';
    if (mode === AudioDenoiseModeUi.OFF) {
      resolvedPluginId = '';
    } else if (mode === AudioDenoiseModeUi.RNNOISE || mode === AudioDenoiseModeUi.GTCRN) {
      resolvedPluginId = BUILTIN_AUDIO_DENOISE_PLUGIN_ID;
    } else {
      const cleanPid: string = pluginId.trim();
      if (cleanPid.length > 0) {
        resolvedPluginId = cleanPid;
      } else {
        for (let i: number = 0; i < this.state.catalog.length; i++) {
          const entry: PluginCatalogItemUi = this.state.catalog[i];
          if (entry.supportsAudio && !entry.isBuiltin) {
            resolvedPluginId = entry.pluginId;
            break;
          }
        }
        if (resolvedPluginId.length === 0) {
          resolvedPluginId = BUILTIN_AUDIO_DENOISE_PLUGIN_ID;
        }
      }
    }

    let resolvedOptions: string = '{}';
    if (mode === AudioDenoiseModeUi.RNNOISE) {
      resolvedOptions = this.mergeAudioEngineOption(optionsJson, 'rnnoise');
    } else if (mode === AudioDenoiseModeUi.GTCRN) {
      resolvedOptions = this.mergeAudioEngineOption(optionsJson, 'gtcrn');
    } else if (mode === AudioDenoiseModeUi.PLUGIN && optionsJson.trim().length > 0) {
      resolvedOptions = optionsJson.trim();
    }

    const nativeMode: AudioNsMode = mode === AudioDenoiseModeUi.OFF
      ? AudioNsMode.OFF
      : AudioNsMode.AI_ENHANCED;

    this.state.audioDenoiseMode = mode;
    this.state.activeAudioPluginId = resolvedPluginId;

    const audioHandle: number = this.boundAudioSourceHandle;
    if (audioHandle <= 0) {
      this.notifyStateChanged();
      return true;
    }

    try {
      MediaEffectNativeBridge.setAudioDenoiseMode(
        audioHandle,
        nativeMode,
        resolvedPluginId,
        resolvedOptions
      );
      this.refresh3aDirectiveInternal(audioHandle);
      this.refreshAudioDiagnosticsInternal(audioHandle);
      this.state.lastActionStatus = KERNEL_STATUS_OK;
      this.state.lastActionError = false;
      this.state.lastActionMessage = '';
      this.notifyStateChanged();
      return true;
    } catch (err) {
      this.refresh3aDirectiveInternal(audioHandle);
      this.refreshAudioDiagnosticsInternal(audioHandle);
      this.recordNativeError(err, 'Audio denoise update failed');
      this.notifyStateChanged();
      return false;
    }
  }

  public refresh3aDirective(audioSourceHandle: number = 0): NativePlatform3aDirective | null {
    const target: number = audioSourceHandle > 0 ? audioSourceHandle : this.boundAudioSourceHandle;
    if (target <= 0) {
      return null;
    }
    const dir: NativePlatform3aDirective | null = this.refresh3aDirectiveInternal(target);
    this.notifyStateChanged();
    return dir;
  }

  public get3aDirectiveForCapturer(audioSourceHandle: number = 0): NativePlatform3aDirective | null {
    const target: number = audioSourceHandle > 0 ? audioSourceHandle : this.boundAudioSourceHandle;
    if (target <= 0) {
      return null;
    }
    try {
      return MediaEffectNativeBridge.getAudio3aDirective(target);
    } catch (err) {
      CohavoraLogger.debug(ME_LOG_TAG, 'get3aDirectiveForCapturer', CohavoraLogger.formatSafeError(err as Object));
      return null;
    }
  }

  public refreshAudioDiagnostics(audioSourceHandle: number = 0): AudioUplinkDiagnosticsUi | null {
    const target: number = audioSourceHandle > 0 ? audioSourceHandle : this.boundAudioSourceHandle;
    if (target <= 0) {
      return null;
    }
    const diag: AudioUplinkDiagnosticsUi | null = this.refreshAudioDiagnosticsInternal(target);
    this.notifyStateChanged();
    return diag;
  }

  public clearActionMessage(): void {
    this.state.lastActionMessage = '';
    this.state.lastActionError = false;
    this.state.e2eeBlockedPluginId = '';
    this.notifyStateChanged();
  }

  public retire(): void {
    this.generation += 1;
    const wasBound: boolean = this.runtimeBoundFlag;
    const videoSrc: number = this.attachedVideoSourceHandle;
    this.runtimeBoundFlag = false;
    this.attachedVideoSourceHandle = 0;
    this.boundAudioSourceHandle = 0;

    this.clearPackDownloadHandler();
    if (wasBound && videoSrc > 0) {
      try {
        MediaEffectNativeBridge.detachVideoEffectSource(videoSrc);
      } catch (err) {
        CohavoraLogger.debug(ME_LOG_TAG, 'retire.detachVideo', CohavoraLogger.formatSafeError(err as Object));
      }
    }

    const preservedVideo: VideoEffectConfigUi = copyVideoEffectConfig(this.state.videoConfig);
    const preservedPresets: Array<VirtualBackgroundPresetUi> = [];
    for (let i: number = 0; i < this.state.virtualBgPresets.length; i++) {
      preservedPresets.push(copyVirtualBgPreset(this.state.virtualBgPresets[i]));
    }
    const preservedMode: AudioDenoiseModeUi = this.state.audioDenoiseMode;
    const preservedAudioPlugin: string = this.state.activeAudioPluginId;

    this.state = createInitialMediaEffectsUiState();
    this.state.videoConfig = preservedVideo;
    this.state.virtualBgPresets = preservedPresets;
    this.state.audioDenoiseMode = preservedMode;
    this.state.activeAudioPluginId = preservedAudioPlugin;
    this.notifyStateChanged();
    this.listeners = [];
  }

  private refreshCatalogInternal(): Array<PluginCatalogItemUi> {
    let raw: string = '';
    try {
      raw = MediaEffectNativeBridge.listCatalogJson();
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'refreshCatalogInternal', err as Object);
      return this.state.catalog;
    }
    const parsed: Array<PluginCatalogItemUi> = this.parseCatalogJson(raw, this.state.e2eeRequired);
    this.state.catalog = parsed;
    let activeVideoPlugin: PluginCatalogItemUi | null = null;
    for (let i: number = 0; i < parsed.length; i++) {
      if (parsed[i].active && parsed[i].supportsVideo) {
        activeVideoPlugin = parsed[i];
        break;
      }
    }
    this.state.virtualBgPresets = this.syncPluginPreset(this.state.virtualBgPresets, activeVideoPlugin);
    return parsed;
  }

  private syncVideoConfigInternal(): VideoEffectConfigUi | null {
    try {
      const jsonStr: string = MediaEffectNativeBridge.getVideoEffectConfigJson();
      const parsed: VideoEffectConfigUi | null = this.parseVideoEffectConfigJson(jsonStr);
      if (parsed !== null) {
        this.state.videoConfig = parsed;
      }
      return parsed;
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'syncVideoConfigInternal', err as Object);
      return null;
    }
  }

  private refresh3aDirectiveInternal(audioSourceHandle: number): NativePlatform3aDirective | null {
    try {
      const dir: NativePlatform3aDirective = MediaEffectNativeBridge.getAudio3aDirective(audioSourceHandle);
      this.state.last3aDirective = dir;
      return dir;
    } catch (err) {
      CohavoraLogger.debug(ME_LOG_TAG, 'refresh3aDirectiveInternal', CohavoraLogger.formatSafeError(err as Object));
      return null;
    }
  }

  private refreshAudioDiagnosticsInternal(audioSourceHandle: number): AudioUplinkDiagnosticsUi | null {
    try {
      const diag: NativeAudioUplinkDiagnostics = MediaEffectNativeBridge.getAudioDiagnostics(audioSourceHandle);
      const ui: AudioUplinkDiagnosticsUi = {
        activeNsBackend: this.mapNsBackend(diag.activeNsBackend),
        framesProcessed: diag.framesProcessed,
        framesFailed: diag.framesFailed,
        framesBypassed: diag.framesBypassed,
        lockWaitP50Us: diag.lockWaitP50Us,
        lockWaitP99Us: diag.lockWaitP99Us,
        lockWaitMaxUs: diag.lockWaitMaxUs,
        frameTimeP50Us: diag.frameTimeP50Us,
        frameTimeP99Us: diag.frameTimeP99Us,
        frameTimeMaxUs: diag.frameTimeMaxUs,
        auxSinkP50Us: diag.auxSinkP50Us,
        auxSinkP99Us: diag.auxSinkP99Us,
        auxSinkMaxUs: diag.auxSinkMaxUs,
        pluginErrors: diag.pluginErrors,
        pluginFaulted: diag.pluginFaulted
      };
      this.state.audioDiagnostics = ui;
      return ui;
    } catch (err) {
      CohavoraLogger.debug(ME_LOG_TAG, 'refreshAudioDiagnosticsInternal', CohavoraLogger.formatSafeError(err as Object));
      return null;
    }
  }

  private mapNsBackend(code: number): AudioNsBackend {
    if (code === AudioNsBackend.WEBRTC_HIGH) {
      return AudioNsBackend.WEBRTC_HIGH;
    }
    if (code === AudioNsBackend.WEBRTC_FALLBACK) {
      return AudioNsBackend.WEBRTC_FALLBACK;
    }
    if (code === AudioNsBackend.AI_PLUGIN) {
      return AudioNsBackend.AI_PLUGIN;
    }
    return AudioNsBackend.DISABLED;
  }

  private mergeAudioEngineOption(rawJson: string, engineName: string): string {
    const parsed: Record<string, Object> | null =
      rawJson.trim().length > 0 ? JsonFieldReader.parseRecord(rawJson) : null;
    const obj: Record<string, Object> = parsed !== null ? parsed : {};
    obj['engine'] = engineName;
    return JSON.stringify(obj);
  }

  private syncPluginPreset(
    current: Array<VirtualBackgroundPresetUi>,
    activeVideoPlugin: PluginCatalogItemUi | null
  ): Array<VirtualBackgroundPresetUi> {
    const base: Array<VirtualBackgroundPresetUi> = [];
    for (let i: number = 0; i < current.length; i++) {
      if (current[i].kind !== VirtualBackgroundPresetKind.PLUGIN) {
        base.push(current[i]);
      }
    }
    if (activeVideoPlugin === null) {
      return base;
    }
    base.push({
      id: `plugin:${activeVideoPlugin.pluginId}`,
      title: activeVideoPlugin.moduleLabel.length > 0
        ? activeVideoPlugin.moduleLabel
        : activeVideoPlugin.pluginId,
      kind: VirtualBackgroundPresetKind.PLUGIN,
      imagePath: '',
      pluginId: activeVideoPlugin.pluginId,
      swatchStartHex: '#FF312E81',
      swatchEndHex: '#FF6366F1',
      isCustom: false,
      available: !activeVideoPlugin.e2eeBlocked
    });
    return base;
  }

  private parseCatalogJson(raw: string, e2eeRequired: boolean): Array<PluginCatalogItemUi> {
    if (raw.trim().length === 0) {
      return [];
    }
    const arr: Array<Object> = JsonFieldReader.parseArray(raw);
    const out: Array<PluginCatalogItemUi> = [];
    for (let i: number = 0; i < arr.length; i++) {
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(arr[i]);
      if (rec === null) {
        continue;
      }
      const pluginId: string = JsonFieldReader.str(rec, 'plugin_id').trim();
      if (pluginId.length === 0) {
        continue;
      }
      const isBuiltin: boolean = JsonFieldReader.bool(rec, 'is_builtin', false);
      const isSigned: boolean = JsonFieldReader.bool(rec, 'is_signed_verified', false);
      const trusted: boolean = isBuiltin || isSigned;
      const capMask: number = JsonFieldReader.num(rec, 'capabilities_mask', 0);
      out.push({
        pluginId: pluginId,
        version: JsonFieldReader.str(rec, 'version', '1.0.0'),
        moduleLabel: JsonFieldReader.str(rec, 'module_label', ''),
        capabilitiesMask: capMask,
        isBuiltin: isBuiltin,
        isSignedVerified: isSigned,
        active: JsonFieldReader.bool(rec, 'active', false),
        e2eeBlocked: e2eeRequired && !trusted,
        supportsAudio: (capMask & PLUGIN_CAP_AUDIO_EFFECT) !== 0,
        supportsVideo: (capMask & PLUGIN_CAP_VIDEO_EFFECT) !== 0,
        supportsInference: (capMask & PLUGIN_CAP_INFERENCE_PROVIDER) !== 0,
        isTrustedForE2ee: trusted
      });
    }
    return out;
  }

  private async decodeAndUploadCustomBackgroundAsync(
    imagePath: string,
    decodeGen: number
  ): Promise<void> {
    const MAX_BG_FILE_BYTES: number = 15 * 1024 * 1024;
    const MAX_BG_EDGE: number = 1280;
    let fileHandle: fileIo.File | null = null;
    let imageSource: image.ImageSource | null = null;
    let pixelMap: image.PixelMap | null = null;
    try {
      fileHandle = fileIo.openSync(imagePath, fileIo.OpenMode.READ_ONLY);
      const statInfo: fileIo.Stat = fileIo.statSync(fileHandle.fd);
      if (statInfo.size <= 0 || statInfo.size > MAX_BG_FILE_BYTES) {
        return;
      }
      const rawBuf: ArrayBuffer = new ArrayBuffer(statInfo.size);
      const readLen: number = fileIo.readSync(fileHandle.fd, rawBuf);
      if (readLen <= 0) {
        return;
      }
      const sliceBuf: ArrayBuffer = readLen === statInfo.size ? rawBuf : rawBuf.slice(0, readLen);
      const created: image.ImageSource | undefined = image.createImageSource(sliceBuf);
      if (created === undefined) {
        return;
      }
      imageSource = created;
      const srcInfo: image.ImageInfo = imageSource.getImageInfoSync();
      const srcW: number = srcInfo.size.width;
      const srcH: number = srcInfo.size.height;
      if (srcW <= 0 || srcH <= 0) {
        return;
      }
      const decodeOpts: image.DecodingOptions = {
        editable: false,
        desiredPixelFormat: image.PixelMapFormat.RGBA_8888
      };
      const maxEdge: number = Math.max(srcW, srcH);
      if (maxEdge > MAX_BG_EDGE) {
        const scale: number = MAX_BG_EDGE / maxEdge;
        decodeOpts.desiredSize = {
          width: Math.max(2, Math.round(srcW * scale)),
          height: Math.max(2, Math.round(srcH * scale))
        };
      }
      pixelMap = await imageSource.createPixelMap(decodeOpts);
      const finalInfo: image.ImageInfo = pixelMap.getImageInfoSync();
      const dstW: number = finalInfo.size.width;
      const dstH: number = finalInfo.size.height;
      const stride: number = pixelMap.getBytesNumberPerRow();
      const totalBytes: number = pixelMap.getPixelBytesNumber();
      if (dstW <= 0 || dstH <= 0 || stride < dstW * 4 || totalBytes < stride * dstH) {
        return;
      }
      const rgbaBuf: ArrayBuffer = new ArrayBuffer(totalBytes);
      await pixelMap.readPixelsToBuffer(rgbaBuf);
      if (
        this.bgDecodeGeneration !== decodeGen ||
        !this.runtimeBoundFlag ||
        this.state.videoConfig.virtualBackground.mode !== VirtualBackgroundModeUi.IMAGE ||
        this.state.videoConfig.virtualBackground.imagePath !== imagePath
      ) {
        return;
      }
      this.setCustomBackgroundRgba(rgbaBuf, dstW, dstH, stride, imagePath);
    } catch (err) {
      CohavoraLogger.warn(ME_LOG_TAG, 'decodeAndUploadCustomBackgroundAsync', err as Object);
    } finally {
      if (pixelMap !== null) {
        try {
          await pixelMap.release();
        } catch (err) {
          CohavoraLogger.debug(ME_LOG_TAG, 'decodeBg.releasePixelMap', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (imageSource !== null) {
        try {
          await imageSource.release();
        } catch (err) {
          CohavoraLogger.debug(ME_LOG_TAG, 'decodeBg.releaseImageSource', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (fileHandle !== null) {
        try {
          fileIo.closeSync(fileHandle.fd);
        } catch (err) {
          CohavoraLogger.debug(ME_LOG_TAG, 'decodeBg.closeFile', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
  }

  private parseVideoEffectConfigJson(raw: string): VideoEffectConfigUi | null {
    if (raw.trim().length === 0) {
      return null;
    }
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(raw);
    if (root === null) {
      return null;
    }
    const vbObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'virtual_background');
    const beautyObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'beauty');
    const reshapeObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'reshape');
    const extObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'external_plugin');

    const vb: VirtualBackgroundConfigUi = {
      mode: parseVirtualBackgroundModeWire(
        vbObj !== null ? JsonFieldReader.str(vbObj, 'mode', 'off') : 'off'
      ),
      blurStrength: vbObj !== null ? JsonFieldReader.num(vbObj, 'blur_strength', 0.65) : 0.65,
      imagePath: vbObj !== null ? JsonFieldReader.str(vbObj, 'image_path', '') : '',
      edgeFeather: vbObj !== null ? JsonFieldReader.num(vbObj, 'edge_feather', 0.50) : 0.50
    };

    const beauty: SkinBeautyConfigUi = {
      enabled: beautyObj !== null ? JsonFieldReader.bool(beautyObj, 'enabled', false) : false,
      smooth: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'smooth', 0.0) : 0.0,
      whiten: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'whiten', 0.0) : 0.0,
      rosiness: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'rosiness', 0.0) : 0.0,
      sharpen: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'sharpen', 0.0) : 0.0,
      lutStrength: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'lut_strength', 0.0) : 0.0,
      lutId: beautyObj !== null ? JsonFieldReader.str(beautyObj, 'lut_id', '') : '',
      backlight: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'backlight', 0.0) : 0.0,
      underEye: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'under_eye', 0.0) : 0.0,
      teethWhiten: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'teeth_whiten', 0.0) : 0.0,
      eyeBrighten: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'eye_brighten', 0.0) : 0.0,
      nasolabial: beautyObj !== null ? JsonFieldReader.num(beautyObj, 'nasolabial', 0.0) : 0.0
    };

    const reshape: FaceReshapeConfigUi = {
      enabled: reshapeObj !== null ? JsonFieldReader.bool(reshapeObj, 'enabled', false) : false,
      maxFaces: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'max_faces', 1) : 1,
      slimFace: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'slim_face', 0.0) : 0.0,
      jawSlim: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'jaw_slim', 0.0) : 0.0,
      chinLength: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'chin_length', 0.0) : 0.0,
      eyeEnlarge: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'eye_enlarge', 0.0) : 0.0,
      noseSlim: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'nose_slim', 0.0) : 0.0,
      mouthWidth: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'mouth_width', 0.0) : 0.0,
      forehead: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'forehead', 0.0) : 0.0,
      browLift: reshapeObj !== null ? JsonFieldReader.num(reshapeObj, 'brow_lift', 0.0) : 0.0
    };

    let paramsJson: string = '{}';
    if (extObj !== null) {
      const paramsObj: Record<string, Object> | null = JsonFieldReader.obj(extObj, 'plugin_params');
      if (paramsObj !== null) {
        paramsJson = JSON.stringify(paramsObj);
      } else {
        const rawParamsStr: string = JsonFieldReader.str(extObj, 'plugin_params_json', '{}').trim();
        if (rawParamsStr.length > 0) {
          paramsJson = rawParamsStr;
        }
      }
    }

    const cfg: VideoEffectConfigUi = {
      schemaVersion: JsonFieldReader.num(root, 'schema_version', 1),
      virtualBackground: vb,
      beauty: beauty,
      reshape: reshape,
      externalPlugin: {
        activePluginId: extObj !== null ? JsonFieldReader.str(extObj, 'active_plugin_id', '') : '',
        active: extObj !== null ? JsonFieldReader.bool(extObj, 'active', false) : false,
        pluginParamsJson: paramsJson
      }
    };
    return normalizeVideoEffectConfig(cfg);
  }

  private extractStatus(err: Object, fallback: number): number {
    if (err instanceof CohavoraNativeAbiError) {
      return err.code;
    }
    return fallback;
  }

  private recordNativeError(err: Object, fallbackMsg: string): void {
    const st: number = this.extractStatus(err, KERNEL_STATUS_INTERNAL_ERROR);
    this.state.lastActionStatus = st;
    this.state.lastActionError = true;
    if (err instanceof CohavoraNativeAbiError) {
      this.state.lastActionMessage = `${err.message} (status=${err.code})`;
    } else {
      this.state.lastActionMessage = fallbackMsg;
    }
  }

  private notifyStateChanged(): void {
    const snap: MediaEffectsUiState = this.getState();
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i].onStateChanged(snap);
    }
  }
}
