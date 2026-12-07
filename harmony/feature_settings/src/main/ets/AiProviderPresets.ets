// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AiAgentProfile,
  AiKeyEndpointMismatch,
  AiModelCapabilities,
  AiProtocolDialect,
  AiSpeechProfile,
  AiSpeechSourceMode,
  UserSettings,
  activeAiProfile,
  activeAiSpeechProfile,
  effectiveAiProfiles,
  effectiveAiSpeechProfiles
} from 'core_model';
import {
  AiEndpointResolver,
  AiModelCapabilitiesResolver,
  AiModelCatalogClient,
  AiModelFetchHandle,
  AiModelListResult,
  VoiceInputSupport
} from 'core_media';

export interface AiChatProviderPreset {
  id: string;
  title: string;
  titleEn: string;
  subtitle: string;
  subtitleEn: string;
  protocol: AiProtocolDialect;
  endpointUrl: string;
  defaultModel: string;
  suggestedModels: Array<string>;
  keyHintPrefix: string;
  isCodingPlan: boolean;
}

export interface AiSpeechProviderPreset {
  id: string;
  title: string;
  titleEn: string;
  subtitle: string;
  subtitleEn: string;
  mode: AiSpeechSourceMode;
  endpointUrl: string;
  defaultModel: string;
  suggestedModels: Array<string>;
  keyHintPrefix: string;
}

export interface AiSpeechSuggestedModel {
  modelId: string;
  fromServer: boolean;
}

export interface AiModelCatalogFetchResult {
  models: Array<string>;
  speechModels: Array<string>;
  capabilitiesByModel: Record<string, AiModelCapabilities>;
  filteredNonChatCount: number;
}

export interface AiModelCatalogCancelableFetch {
  promise: Promise<AiModelCatalogFetchResult>;
  cancel: () => void;
}

export const LOCAL_LOOPBACK_OLLAMA_EXAMPLE: string = 'http://127.0.0.1:11434/v1';

const ENDPOINT_SUFFIXES: Array<string> = [
  '/chat/completions',
  '/responses',
  '/messages',
  '/audio/transcriptions',
  '/audio/translations',
  '/transcriptions',
  '/speech-to-text',
  '/stt'
];

export const CHAT_PROVIDER_PRESETS: Array<AiChatProviderPreset> = [
  {
    id: 'zhipu_paas',
    title: '智谱开放平台',
    titleEn: 'Zhipu Open Platform',
    subtitle: '通用对话标准接口 · 默认 glm-4.5',
    subtitleEn: 'Standard OpenAI API · Default glm-4.5',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://open.bigmodel.cn/api/paas/v4',
    defaultModel: 'glm-4.5',
    suggestedModels: ['glm-4.5', 'glm-4.5-flash', 'glm-4.6', 'glm-4.5-air', 'glm-4v-plus'],
    keyHintPrefix: 'API Key',
    isCodingPlan: false
  },
  {
    id: 'zhipu_coding',
    title: '智谱 Coding 套餐',
    titleEn: 'Zhipu Coding Plan',
    subtitle: 'GLM Coding 专用接口 · 默认 glm-5.4',
    subtitleEn: 'Dedicated Coding Plan API · Default glm-5.4',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://open.bigmodel.cn/api/coding/paas/v4',
    defaultModel: 'glm-5.4',
    suggestedModels: ['glm-5.4', 'glm-4.7', 'glm-4.6', 'glm-4.5', 'glm-4.5-air'],
    keyHintPrefix: 'Coding API Key',
    isCodingPlan: true
  },
  {
    id: 'deepseek',
    title: 'DeepSeek',
    titleEn: 'DeepSeek',
    subtitle: 'DeepSeek V3 / R1 推理模型 · 默认 deepseek-chat',
    subtitleEn: 'DeepSeek Chat & Reasoner · Default deepseek-chat',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://api.deepseek.com/v1',
    defaultModel: 'deepseek-chat',
    suggestedModels: ['deepseek-chat', 'deepseek-reasoner'],
    keyHintPrefix: 'sk-...',
    isCodingPlan: false
  },
  {
    id: 'dashscope',
    title: '阿里云百炼',
    titleEn: 'Alibaba Bailian',
    subtitle: 'DashScope 兼容接口 · 默认 qwen-plus',
    subtitleEn: 'DashScope Compatible Mode · Default qwen-plus',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://dashscope.aliyuncs.com/compatible-mode/v1',
    defaultModel: 'qwen-plus',
    suggestedModels: ['qwen-plus', 'qwen-max', 'qwen-turbo', 'qwq-plus', 'qwen-vl-max'],
    keyHintPrefix: 'sk-...',
    isCodingPlan: false
  },
  {
    id: 'siliconflow',
    title: '硅基流动',
    titleEn: 'SiliconFlow',
    subtitle: '高速托管开源模型 · 默认 Qwen/Qwen2.5-72B-Instruct',
    subtitleEn: 'Managed Open Models · Default Qwen2.5-72B',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://api.siliconflow.cn/v1',
    defaultModel: 'Qwen/Qwen2.5-72B-Instruct',
    suggestedModels: ['Qwen/Qwen2.5-72B-Instruct', 'deepseek-ai/DeepSeek-V3', 'deepseek-ai/DeepSeek-R1'],
    keyHintPrefix: 'sk-...',
    isCodingPlan: false
  },
  {
    id: 'openai',
    title: 'OpenAI',
    titleEn: 'OpenAI',
    subtitle: 'GPT-4o / o4-mini 官方接口 · 默认 gpt-4o-mini',
    subtitleEn: 'Official GPT / o-series API · Default gpt-4o-mini',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: 'https://api.openai.com/v1',
    defaultModel: 'gpt-4o-mini',
    suggestedModels: ['gpt-4o-mini', 'gpt-4o', 'gpt-4.1-mini', 'o4-mini'],
    keyHintPrefix: 'sk-...',
    isCodingPlan: false
  },
  {
    id: 'anthropic',
    title: 'Anthropic Claude',
    titleEn: 'Anthropic Claude',
    subtitle: 'Claude Messages 原生协议 · 默认 claude-sonnet-4-20250514',
    subtitleEn: 'Anthropic Messages API · Default claude-sonnet-4-20250514',
    protocol: AiProtocolDialect.ANTHROPIC_MESSAGES_SSE,
    endpointUrl: 'https://api.anthropic.com/v1',
    defaultModel: 'claude-sonnet-4-20250514',
    suggestedModels: ['claude-sonnet-4-20250514', 'claude-3-7-sonnet-latest', 'claude-3-5-haiku-latest'],
    keyHintPrefix: 'sk-ant-...',
    isCodingPlan: false
  },
  {
    id: 'gemini',
    title: 'Google Gemini',
    titleEn: 'Google Gemini',
    subtitle: 'Gemini GenerateContent 协议 · 默认 gemini-2.5-flash',
    subtitleEn: 'Gemini Native API · Default gemini-2.5-flash',
    protocol: AiProtocolDialect.GEMINI_SSE,
    endpointUrl: 'https://generativelanguage.googleapis.com/v1beta',
    defaultModel: 'gemini-2.5-flash',
    suggestedModels: ['gemini-2.5-flash', 'gemini-2.5-pro', 'gemini-2.0-flash'],
    keyHintPrefix: 'AIza...',
    isCodingPlan: false
  }
];

export const SPEECH_PROVIDER_PRESETS: Array<AiSpeechProviderPreset> = [
  {
    id: 'follow_chat',
    title: '复用对话配置',
    titleEn: 'Follow Chat Config',
    subtitle: '自动继承当前对话配置档的端点与密钥',
    subtitleEn: 'Inherit endpoint & key from active chat profile',
    mode: AiSpeechSourceMode.FOLLOW_CHAT,
    endpointUrl: '',
    defaultModel: '',
    suggestedModels: [],
    keyHintPrefix: ''
  },
  {
    id: 'zhipu_asr',
    title: '智谱 ASR',
    titleEn: 'Zhipu ASR',
    subtitle: '智谱开放平台语音识别 · 默认 glm-asr-2512',
    subtitleEn: 'Zhipu Speech Recognition · Default glm-asr-2512',
    mode: AiSpeechSourceMode.CUSTOM_PROFILE,
    endpointUrl: 'https://open.bigmodel.cn/api/paas/v4',
    defaultModel: 'glm-asr-2512',
    suggestedModels: ['glm-asr-2512'],
    keyHintPrefix: 'API Key'
  },
  {
    id: 'siliconflow_asr',
    title: '硅基流动 SenseVoice',
    titleEn: 'SiliconFlow SenseVoice',
    subtitle: '多语种高精度识别 · 默认 FunAudioLLM/SenseVoiceSmall',
    subtitleEn: 'Multilingual ASR · Default SenseVoiceSmall',
    mode: AiSpeechSourceMode.CUSTOM_PROFILE,
    endpointUrl: 'https://api.siliconflow.cn/v1',
    defaultModel: 'FunAudioLLM/SenseVoiceSmall',
    suggestedModels: ['FunAudioLLM/SenseVoiceSmall', 'TeleAI/TeleSpeechASR'],
    keyHintPrefix: 'sk-...'
  },
  {
    id: 'groq_whisper',
    title: 'Groq Whisper',
    titleEn: 'Groq Whisper',
    subtitle: '极速 Whisper 转写 · 默认 whisper-large-v3-turbo',
    subtitleEn: 'Ultra-fast Whisper · Default whisper-large-v3-turbo',
    mode: AiSpeechSourceMode.CUSTOM_PROFILE,
    endpointUrl: 'https://api.groq.com/openai/v1',
    defaultModel: 'whisper-large-v3-turbo',
    suggestedModels: ['whisper-large-v3-turbo', 'whisper-large-v3'],
    keyHintPrefix: 'gsk_...'
  },
  {
    id: 'openai_whisper',
    title: 'OpenAI Whisper',
    titleEn: 'OpenAI Whisper',
    subtitle: 'OpenAI 语音转写标准接口 · 默认 whisper-1',
    subtitleEn: 'OpenAI Audio Transcriptions · Default whisper-1',
    mode: AiSpeechSourceMode.CUSTOM_PROFILE,
    endpointUrl: 'https://api.openai.com/v1',
    defaultModel: 'whisper-1',
    suggestedModels: ['whisper-1', 'gpt-4o-mini-transcribe', 'gpt-4o-transcribe'],
    keyHintPrefix: 'sk-...'
  }
];

export function getChatProviderPresets(): Array<AiChatProviderPreset> {
  return CHAT_PROVIDER_PRESETS;
}

export function getSpeechProviderPresets(): Array<AiSpeechProviderPreset> {
  return SPEECH_PROVIDER_PRESETS;
}

export function findChatProviderPresetById(presetId: string): AiChatProviderPreset | null {
  const clean: string = presetId.trim().toLowerCase();
  const normalizedId: string = clean === 'zhipu_open'
    ? 'zhipu_paas'
    : (clean === 'bailian' ? 'dashscope' : clean);
  for (let i: number = 0; i < CHAT_PROVIDER_PRESETS.length; i++) {
    if (CHAT_PROVIDER_PRESETS[i].id === normalizedId) {
      return CHAT_PROVIDER_PRESETS[i];
    }
  }
  return null;
}

export function findSpeechProviderPresetById(presetId: string): AiSpeechProviderPreset | null {
  const clean: string = presetId.trim().toLowerCase();
  let normalizedId: string = clean;
  if (clean === 'reuse_chat') {
    normalizedId = 'follow_chat';
  } else if (clean === 'groq_asr') {
    normalizedId = 'groq_whisper';
  } else if (clean === 'openai_asr') {
    normalizedId = 'openai_whisper';
  }
  for (let i: number = 0; i < SPEECH_PROVIDER_PRESETS.length; i++) {
    if (SPEECH_PROVIDER_PRESETS[i].id === normalizedId) {
      return SPEECH_PROVIDER_PRESETS[i];
    }
  }
  return null;
}

export function chatPresetTitle(preset: AiChatProviderPreset, isZh: boolean): string {
  return isZh ? preset.title : preset.titleEn;
}

export function chatPresetSubtitle(preset: AiChatProviderPreset, isZh: boolean): string {
  return isZh ? preset.subtitle : preset.subtitleEn;
}

export function speechPresetTitle(preset: AiSpeechProviderPreset, isZh: boolean): string {
  return isZh ? preset.title : preset.titleEn;
}

export function speechPresetSubtitle(preset: AiSpeechProviderPreset, isZh: boolean): string {
  return isZh ? preset.subtitle : preset.subtitleEn;
}

function normalizeEndpointForMatch(raw: string): string {
  let clean: string = raw.trim().toLowerCase();
  while (clean.endsWith('/')) {
    clean = clean.substring(0, clean.length - 1);
  }
  for (let i: number = 0; i < ENDPOINT_SUFFIXES.length; i++) {
    const suffix: string = ENDPOINT_SUFFIXES[i];
    if (clean.endsWith(suffix)) {
      clean = clean.substring(0, clean.length - suffix.length);
      break;
    }
  }
  while (clean.endsWith('/')) {
    clean = clean.substring(0, clean.length - 1);
  }
  return clean;
}

export function matchChatProviderPreset(
  endpointUrl: string,
  protocol: AiProtocolDialect
): AiChatProviderPreset | null {
  const normalized: string = normalizeEndpointForMatch(endpointUrl);
  if (normalized.length === 0) {
    return null;
  }
  for (let i: number = 0; i < CHAT_PROVIDER_PRESETS.length; i++) {
    const p: AiChatProviderPreset = CHAT_PROVIDER_PRESETS[i];
    const base: string = normalizeEndpointForMatch(p.endpointUrl);
    if (p.protocol === protocol && base === normalized) {
      return p;
    }
  }
  for (let i: number = 0; i < CHAT_PROVIDER_PRESETS.length; i++) {
    const p: AiChatProviderPreset = CHAT_PROVIDER_PRESETS[i];
    const base: string = normalizeEndpointForMatch(p.endpointUrl);
    if (p.protocol === protocol && (normalized === base || normalized.startsWith(`${base}/`))) {
      return p;
    }
  }
  for (let i: number = 0; i < CHAT_PROVIDER_PRESETS.length; i++) {
    const p: AiChatProviderPreset = CHAT_PROVIDER_PRESETS[i];
    const base: string = normalizeEndpointForMatch(p.endpointUrl);
    if (normalized === base || normalized.startsWith(`${base}/`)) {
      return p;
    }
  }
  return null;
}

export function matchSpeechProviderPreset(
  mode: AiSpeechSourceMode,
  endpointUrl: string
): AiSpeechProviderPreset | null {
  if (mode === AiSpeechSourceMode.FOLLOW_CHAT) {
    return SPEECH_PROVIDER_PRESETS[0];
  }
  const normalized: string = normalizeEndpointForMatch(endpointUrl);
  if (normalized.length === 0) {
    return null;
  }
  for (let i: number = 1; i < SPEECH_PROVIDER_PRESETS.length; i++) {
    const p: AiSpeechProviderPreset = SPEECH_PROVIDER_PRESETS[i];
    const base: string = normalizeEndpointForMatch(p.endpointUrl);
    if (normalized === base || normalized.startsWith(`${base}/`)) {
      return p;
    }
  }
  return null;
}

export function isLoopbackAiEndpoint(rawUrl: string): boolean {
  const clean: string = rawUrl.trim();
  if (clean.length === 0) {
    return false;
  }
  if (!AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(clean, false)) {
    return false;
  }
  const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(clean);
  return host.length > 0 && AiModelCapabilitiesResolver.isLoopbackHost(host);
}

export function isAllowedAiEndpointUri(rawUrl: string): boolean {
  return AiModelCapabilitiesResolver.isAllowedAiEndpointUri(rawUrl);
}

export function isAllowedSpeechEndpointUri(
  rawUrl: string,
  allowCleartextHttp: boolean = false
): boolean {
  return AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(rawUrl, allowCleartextHttp);
}

export function isSameSpeechOrigin(chatEndpointUrl: string, speechEndpointUrl: string): boolean {
  return AiModelCapabilitiesResolver.isSameSpeechOrigin(chatEndpointUrl, speechEndpointUrl);
}

export function detectKeyEndpointMismatch(
  endpointUrl: string,
  apiKey: string
): AiKeyEndpointMismatch {
  return AiModelCapabilitiesResolver.detectKeyEndpointMismatch(endpointUrl, apiKey);
}

export function findInvalidCustomHeaderLines(rawText: string): Array<string> {
  return AiModelCapabilitiesResolver.findInvalidCustomHeaderLines(rawText);
}

export function parseCustomHeaders(rawText: string): Record<string, string> {
  return AiModelCapabilitiesResolver.parseCustomHeaders(rawText);
}

export function formatCustomHeaders(map: Record<string, string> | undefined): string {
  return AiModelCapabilitiesResolver.formatCustomHeaders(map ?? {});
}

export function resolveModelsUrlWithProtocol(
  endpointUrl: string,
  protocol: AiProtocolDialect
): string {
  return AiModelCapabilitiesResolver.resolveModelsUrlWithProtocol(endpointUrl, protocol);
}

export function resolveChatPreviewUrl(
  endpointUrl: string,
  protocol: AiProtocolDialect,
  model: string
): string {
  const trimmed: string = endpointUrl.trim();
  if (trimmed.length === 0) {
    return '';
  }
  try {
    if (protocol === AiProtocolDialect.OPENAI_RESPONSES_SSE) {
      return AiEndpointResolver.resolveResponsesUrl(trimmed);
    }
    if (protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      return AiEndpointResolver.resolveAnthropicMessagesUrl(trimmed);
    }
    if (protocol === AiProtocolDialect.GEMINI_SSE) {
      const cleanModel: string = model.trim().length > 0 ? model.trim() : 'gemini-2.5-flash';
      return AiEndpointResolver.buildGeminiUrl(trimmed, cleanModel, true);
    }
    return AiEndpointResolver.resolveChatCompletionsUrl(trimmed);
  } catch (_) {
    return '';
  }
}

export function resolveSpeechEndpointPreviewUrl(
  endpointUrl: string,
  model: string = ''
): string {
  const trimmed: string = endpointUrl.trim();
  if (trimmed.length === 0) {
    return '';
  }
  try {
    return VoiceInputSupport.resolveSpeechEndpointPlan(trimmed, model, true, false).resolvedUrl;
  } catch (_) {
    return '';
  }
}

export function inferDefaultSpeechModel(endpointUrl: string): string {
  return VoiceInputSupport.inferDefaultSpeechModel(endpointUrl);
}

export function suggestedSpeechModelsForEndpoint(
  endpointUrl: string,
  fetchedSpeechModels: Array<string> = []
): Array<AiSpeechSuggestedModel> {
  const serverLower: Set<string> = new Set<string>();
  for (let i: number = 0; i < fetchedSpeechModels.length; i++) {
    const clean: string = fetchedSpeechModels[i].trim().toLowerCase();
    if (clean.length > 0) {
      serverLower.add(clean);
    }
  }
  const merged: Array<string> = AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(
    endpointUrl,
    fetchedSpeechModels
  );
  const out: Array<AiSpeechSuggestedModel> = [];
  for (let i: number = 0; i < merged.length; i++) {
    const id: string = merged[i];
    out.push({
      modelId: id,
      fromServer: serverLower.has(id.toLowerCase())
    });
  }
  return out;
}

export function inferModelCapabilities(modelId: string): AiModelCapabilities {
  return AiModelCapabilitiesResolver.inferModelCapabilities(modelId);
}

export function isSpeechTranscriptionModel(
  modelId: string,
  obj: Record<string, Object> | null = null
): boolean {
  return AiModelCatalogClient.isSpeechTranscriptionModel(modelId, obj);
}

export function fetchAiModelCatalog(
  endpoint: string,
  apiKey: string,
  protocol: AiProtocolDialect = AiProtocolDialect.OPENAI_CHAT_SSE,
  customHeaders: Record<string, string> = {},
  connectTimeoutMs: number = 10000,
  idleTimeoutMs: number = 30000,
  includeSpeechModels: boolean = false
): AiModelCatalogCancelableFetch {
  const handle: AiModelFetchHandle = includeSpeechModels
    ? AiModelCatalogClient.fetchSpeechModels(
      endpoint,
      apiKey,
      protocol,
      customHeaders,
      connectTimeoutMs,
      idleTimeoutMs
    )
    : AiModelCatalogClient.fetchModels(
      endpoint,
      apiKey,
      protocol,
      customHeaders,
      connectTimeoutMs,
      idleTimeoutMs
    );

  const wrapped = async (): Promise<AiModelCatalogFetchResult> => {
    const res: AiModelListResult = await handle.promise;
    const caps: Record<string, AiModelCapabilities> = res.capabilities ?? {};
    for (let i: number = 0; i < res.models.length; i++) {
      const id: string = res.models[i];
      if (caps[id] === undefined) {
        caps[id] = AiModelCapabilitiesResolver.inferModelCapabilities(id);
      }
    }
    return {
      models: res.models,
      speechModels: res.speechModels ?? [],
      capabilitiesByModel: caps,
      filteredNonChatCount: res.filteredNonChatCount
    };
  };

  return {
    promise: wrapped(),
    cancel: handle.cancel
  };
}

export function effectiveChatProfiles(settings: UserSettings): Array<AiAgentProfile> {
  return effectiveAiProfiles(settings);
}

export function activeChatProfile(settings: UserSettings): AiAgentProfile {
  return activeAiProfile(settings);
}

export function effectiveSpeechProfiles(settings: UserSettings): Array<AiSpeechProfile> {
  return effectiveAiSpeechProfiles(settings);
}

export function activeSpeechProfile(settings: UserSettings): AiSpeechProfile {
  return activeAiSpeechProfile(settings);
}
