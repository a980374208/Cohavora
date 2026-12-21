// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum MeetingSpeechMode {
  OFF = 'off',
  STARTING = 'starting',
  DEVICE = 'device',
  ROOM_AGENT = 'room_agent',
  CONFLICT = 'conflict',
  FAILED = 'failed'
}

export enum AiProtocolDialect {
  OPENAI_CHAT_SSE = 'openai_chat_sse',
  OPENAI_RESPONSES_SSE = 'openai_responses_sse',
  ANTHROPIC_MESSAGES_SSE = 'anthropic_messages_sse',
  GEMINI_SSE = 'gemini_sse'
}

export enum AiReasoningEffort {
  DEFAULT = 'default',
  LOW = 'low',
  MEDIUM = 'medium',
  HIGH = 'high',
  XHIGH = 'xhigh'
}

export enum AiChatMode {
  AGENT = 'agent',
  ASK = 'ask'
}

export enum AiSecretStoragePolicy {
  ENCRYPTED_STORE = 'encrypted_store',
  MEMORY_ONLY = 'memory_only'
}

export enum AiSpeechSourceMode {
  FOLLOW_CHAT = 'follow_chat',
  CUSTOM_PROFILE = 'custom_profile'
}

export enum AiVoiceInputMode {
  AUTO = 'auto',
  SYSTEM = 'system',
  CLOUD = 'cloud'
}

export enum MeetingMinutesSource {
  AI_GENERATED = 'ai_generated',
  LOCAL_AUTO = 'local_auto',
  MANUAL = 'manual'
}

export enum AiCaptionDisplayMode {
  BILINGUAL = 'bilingual',
  TRANSLATED_ONLY = 'translated_only',
  ORIGINAL_ONLY = 'original_only'
}

export enum AiTranslationWorkingMode {
  LOCAL_ONLY = 'local_only',
  ROOM_AGENT_IF_AVAILABLE = 'room_agent_if_available'
}

export enum AiCapabilitySupport {
  UNKNOWN = 'unknown',
  SUPPORTED = 'supported',
  UNSUPPORTED = 'unsupported'
}

export interface AiModelCapabilities {
  modelId: string;
  reasoningSupport: AiCapabilitySupport;
  visionSupport: AiCapabilitySupport;
  source: string;
}

export enum AiKeyEndpointMismatchSeverity {
  NONE = 'none',
  WARNING = 'warning',
  CRITICAL = 'critical'
}

export enum AiKeyEndpointMismatchKind {
  NONE = 'none',
  BAILIAN_CODING_KEY_WITH_STANDARD_ENDPOINT = 'bailian_coding_key_with_standard_endpoint',
  BAILIAN_STANDARD_KEY_WITH_CODING_ENDPOINT = 'bailian_standard_key_with_coding_endpoint',
  GROQ_KEY_WITH_NON_GROQ_ENDPOINT = 'groq_key_with_non_groq_endpoint'
}

export interface AiKeyEndpointMismatch {
  severity: AiKeyEndpointMismatchSeverity;
  kind: AiKeyEndpointMismatchKind;
  suggestedEndpoint: string;
}

export enum CopilotContextChipKind {
  MEETING_CHAT = 'meeting_chat',
  TRANSCRIPT = 'transcript',
  TELEMETRY = 'telemetry',
  PARTICIPANTS = 'participants',
  SCHEDULE = 'schedule'
}

export interface CopilotSlashCommand {
  command: string;
  label: string;
  description: string;
  inMeetingOnly: boolean;
  immediate: boolean;
  template: string;
  autoChips: Array<CopilotContextChipKind>;
}

export const DEFAULT_AI_AGENT_PROFILE_ID: string = 'default';
export const DEFAULT_AI_SPEECH_PROFILE_ID: string = 'speech_default';
export const MAX_AI_PROFILES: number = 12;
export const MAX_COPILOT_IMAGES_PER_MESSAGE: number = 4;

export interface CopilotImageAttachment {
  id: string;
  fileName: string;
  mimeType: string;
  base64Data: string;
  width: number;
  height: number;
  originalSizeBytes: number;
}

export function isValidCopilotImageAttachment(img: CopilotImageAttachment): boolean {
  return (
    img.mimeType.startsWith('image/') &&
    img.base64Data.trim().length > 0 &&
    img.width > 0 &&
    img.height > 0
  );
}

export function copilotImageToDataUrl(img: CopilotImageAttachment): string {
  return `data:${img.mimeType};base64,${img.base64Data}`;
}

export interface CopilotActionItemUi {
  owner: string;
  task: string;
}

export function copilotContextChipHashTag(chip: CopilotContextChipKind): string {
  switch (chip) {
    case CopilotContextChipKind.MEETING_CHAT:
      return '#meeting-chat';
    case CopilotContextChipKind.TRANSCRIPT:
      return '#transcript';
    case CopilotContextChipKind.TELEMETRY:
      return '#telemetry';
    case CopilotContextChipKind.PARTICIPANTS:
      return '#participants';
    case CopilotContextChipKind.SCHEDULE:
      return '#schedule';
  }
}

export interface AiAgentProfile {
  id: string;
  name: string;
  protocol: AiProtocolDialect;
  endpointUrl: string;
  model: string;
  systemPrompt: string;
  reasoningEffort: AiReasoningEffort;
  temperature: number;
  maxContextMessages: number;
  persistHistory: boolean;
  enableSemanticFollowups?: boolean;
  secretPolicy: AiSecretStoragePolicy;
  customHeaders: Record<string, string>;
  connectTimeoutMs: number;
  idleTimeoutMs: number;
  supportsVision: boolean;
  supportsReasoning: boolean;
}

export interface AiSpeechProfile {
  id: string;
  name: string;
  endpointUrl: string;
  model: string;
  language: string;
  prompt: string;
  secretPolicy: AiSecretStoragePolicy;
  customHeaders: Record<string, string>;
  connectTimeoutMs: number;
  idleTimeoutMs: number;
}

export function copyStringMap(src: Record<string, string> | undefined): Record<string, string> {
  const out: Record<string, string> = {};
  if (src === undefined) {
    return out;
  }
  const keys: Array<string> = Object.keys(src);
  for (let i: number = 0; i < keys.length; i++) {
    const k: string = keys[i];
    const v: string | undefined = src[k];
    if (v !== undefined) {
      out[k] = v;
    }
  }
  return out;
}

export function createDefaultAiAgentProfile(id: string = DEFAULT_AI_AGENT_PROFILE_ID): AiAgentProfile {
  return {
    id: id,
    name: '',
    protocol: AiProtocolDialect.OPENAI_CHAT_SSE,
    endpointUrl: '',
    model: 'gpt-4o-mini',
    systemPrompt: '',
    reasoningEffort: AiReasoningEffort.DEFAULT,
    temperature: 0.7,
    maxContextMessages: 16,
    persistHistory: true,
    enableSemanticFollowups: true,
    secretPolicy: AiSecretStoragePolicy.ENCRYPTED_STORE,
    customHeaders: {},
    connectTimeoutMs: 10000,
    idleTimeoutMs: 30000,
    supportsVision: false,
    supportsReasoning: false
  };
}

export function cloneAiAgentProfile(src: AiAgentProfile): AiAgentProfile {
  return {
    id: src.id,
    name: src.name,
    protocol: src.protocol,
    endpointUrl: src.endpointUrl,
    model: src.model,
    systemPrompt: src.systemPrompt,
    reasoningEffort: src.reasoningEffort,
    temperature: src.temperature,
    maxContextMessages: src.maxContextMessages,
    persistHistory: src.persistHistory,
    secretPolicy: src.secretPolicy,
    customHeaders: copyStringMap(src.customHeaders),
    connectTimeoutMs: src.connectTimeoutMs,
    idleTimeoutMs: src.idleTimeoutMs,
    supportsVision: src.supportsVision,
    supportsReasoning: src.supportsReasoning,
    enableSemanticFollowups: src.enableSemanticFollowups
  };
}

export function createDefaultAiSpeechProfile(id: string = DEFAULT_AI_SPEECH_PROFILE_ID): AiSpeechProfile {
  return {
    id: id,
    name: '',
    endpointUrl: '',
    model: '',
    language: 'auto',
    prompt: '',
    secretPolicy: AiSecretStoragePolicy.ENCRYPTED_STORE,
    customHeaders: {},
    connectTimeoutMs: 10000,
    idleTimeoutMs: 60000
  };
}

export function cloneAiSpeechProfile(src: AiSpeechProfile): AiSpeechProfile {
  return {
    id: src.id,
    name: src.name,
    endpointUrl: src.endpointUrl,
    model: src.model,
    language: src.language,
    prompt: src.prompt,
    secretPolicy: src.secretPolicy,
    customHeaders: copyStringMap(src.customHeaders),
    connectTimeoutMs: src.connectTimeoutMs,
    idleTimeoutMs: src.idleTimeoutMs
  };
}

export function aiProtocolDialectFromWire(raw: string | undefined): AiProtocolDialect {
  const clean: string = (raw ?? '').trim().toLowerCase();
  if (clean === AiProtocolDialect.OPENAI_RESPONSES_SSE || clean === 'openairesponsessse') {
    return AiProtocolDialect.OPENAI_RESPONSES_SSE;
  }
  if (clean === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE || clean === 'anthropicmessagessse' || clean === 'anthropic') {
    return AiProtocolDialect.ANTHROPIC_MESSAGES_SSE;
  }
  if (clean === AiProtocolDialect.GEMINI_SSE || clean === 'geminisse' || clean === 'gemini') {
    return AiProtocolDialect.GEMINI_SSE;
  }
  return AiProtocolDialect.OPENAI_CHAT_SSE;
}

export function aiReasoningEffortFromWire(raw: string | undefined): AiReasoningEffort {
  const clean: string = (raw ?? '').trim().toLowerCase();
  if (clean === AiReasoningEffort.LOW) {
    return AiReasoningEffort.LOW;
  }
  if (clean === AiReasoningEffort.MEDIUM) {
    return AiReasoningEffort.MEDIUM;
  }
  if (clean === AiReasoningEffort.HIGH) {
    return AiReasoningEffort.HIGH;
  }
  if (clean === AiReasoningEffort.XHIGH || clean === 'extra') {
    return AiReasoningEffort.XHIGH;
  }
  return AiReasoningEffort.DEFAULT;
}

export function aiChatModeFromWire(raw: string | undefined): AiChatMode {
  const clean: string = (raw ?? '').trim().toLowerCase();
  return clean === AiChatMode.ASK ? AiChatMode.ASK : AiChatMode.AGENT;
}

export function aiSecretPolicyFromWire(raw: string | undefined): AiSecretStoragePolicy {
  const clean: string = (raw ?? '').trim().toLowerCase();
  return clean === AiSecretStoragePolicy.MEMORY_ONLY || clean === 'memoryonly'
    ? AiSecretStoragePolicy.MEMORY_ONLY
    : AiSecretStoragePolicy.ENCRYPTED_STORE;
}

export function aiSpeechSourceModeFromWire(raw: string | undefined): AiSpeechSourceMode {
  const clean: string = (raw ?? '').trim().toLowerCase();
  return clean === AiSpeechSourceMode.CUSTOM_PROFILE || clean === 'customprofile'
    ? AiSpeechSourceMode.CUSTOM_PROFILE
    : AiSpeechSourceMode.FOLLOW_CHAT;
}

export function aiVoiceInputModeFromWire(raw: string | undefined): AiVoiceInputMode {
  const clean: string = (raw ?? '').trim().toLowerCase();
  if (clean === AiVoiceInputMode.SYSTEM) {
    return AiVoiceInputMode.SYSTEM;
  }
  if (clean === AiVoiceInputMode.CLOUD) {
    return AiVoiceInputMode.CLOUD;
  }
  return AiVoiceInputMode.AUTO;
}

export function aiCaptionDisplayModeFromWire(raw: string | undefined): AiCaptionDisplayMode {
  const clean: string = (raw ?? '').trim().toLowerCase();
  if (clean === AiCaptionDisplayMode.TRANSLATED_ONLY || clean === 'translatedonly') {
    return AiCaptionDisplayMode.TRANSLATED_ONLY;
  }
  if (clean === AiCaptionDisplayMode.ORIGINAL_ONLY || clean === 'originalonly') {
    return AiCaptionDisplayMode.ORIGINAL_ONLY;
  }
  return AiCaptionDisplayMode.BILINGUAL;
}

export function aiTranslationWorkingModeFromWire(raw: string | undefined): AiTranslationWorkingMode {
  const clean: string = (raw ?? '').trim().toLowerCase();
  return clean === AiTranslationWorkingMode.LOCAL_ONLY || clean === 'localonly'
    ? AiTranslationWorkingMode.LOCAL_ONLY
    : AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE;
}

export type CopilotRole = 'user' | 'assistant' | 'error';

export type CopilotPendingActionStatus =
  | 'pending'
  | 'confirmed'
  | 'rejected'
  | 'executed'
  | 'failed';

export type CopilotToolStepStatus = 'running' | 'pending' | 'done' | 'rejected' | 'failed';

export interface CopilotToolStepUi {
  id: string;
  toolId: string;
  label: string;
  status: CopilotToolStepStatus;
  summary: string;
  pendingId?: string;
}

export enum CopilotFollowupSubmitMode {
  SEND = 0,
  PREFILL = 1,
  CONTINUE_TURN = 2
}

export enum CopilotFollowupEffect {
  READ = 0,
  WRITE_PROPOSAL = 1,
  CONFIRM_CONTINUE = 2
}

export interface CopilotFollowupUi {
  label: string;
  prompt: string;
  primary?: boolean;
  id?: string;
  intent?: string;
  submitMode?: CopilotFollowupSubmitMode;
  effect?: CopilotFollowupEffect;
  targetToolId?: string;
  requiredArgsJson?: string;
  contextSource?: string;
  sessionId?: string;
  assistantMessageId?: string;
  turnGen?: number;
  meetingGen?: number;
  authGen?: number;
}

export interface CopilotPendingActionUi {
  id: string;
  toolId: string;
  preview: string;
  status: CopilotPendingActionStatus;
  resultText: string;
  callId?: string;
  inMeeting?: boolean;
}

export interface CopilotMessageUi {
  id: string;
  role: CopilotRole;
  content: string;
  createdAtMs: number;
  images?: Array<CopilotImageAttachment>;
  pendingActions?: Array<CopilotPendingActionUi>;
  thinking?: string;
  thinkingDurationMs?: number;
  toolSteps?: Array<CopilotToolStepUi>;
  followups?: Array<CopilotFollowupUi>;
  streaming?: boolean;
  canceled?: boolean;
  errorText?: string;
  contextChips?: Array<CopilotContextChipKind>;
}

export interface CopilotSessionSummaryUi {
  id: string;
  title: string;
  updatedAtMs: number;
  messageCount: number;
}

export interface CopilotProbeResultUi {
  ok: boolean;
  probing?: boolean;
  statusCode: number;
  latencyMs: number;
  message: string;
  detectedDialect?: AiProtocolDialect;
}

export interface CopilotConversationUiState {
  sessions: Array<CopilotSessionSummaryUi>;
  activeSessionId: string;
  activeSessionTitle: string;
  chatMode: AiChatMode;
  streaming: boolean;
  e2eeAuthorized: boolean;
  canRetryLastTurn: boolean;
  followupSuggestions: Array<CopilotFollowupUi>;
  activeChips: Array<CopilotContextChipKind>;
  statusText: string;
  activeActionIds?: Array<string>;
}

export function createIdleCopilotConversationState(): CopilotConversationUiState {
  return {
    sessions: [],
    activeSessionId: '',
    activeSessionTitle: '',
    chatMode: AiChatMode.AGENT,
    streaming: false,
    e2eeAuthorized: false,
    canRetryLastTurn: false,
    followupSuggestions: [],
    activeChips: [],
    statusText: '',
    activeActionIds: []
  };
}

export interface SavedMeetingMinutesItem {
  id: string;
  meetingId: string;
  meetingTitle: string;
  createdAtMs: number;
  summary: string;
  keyPoints: Array<string>;
  decisions: Array<string>;
  actionItems: Array<string>;
  actionItemsStructured?: Array<CopilotActionItemUi>;
  markdown: string;
  source: 'native_c_extractor' | 'llm_enhanced';
  minutesSource?: MeetingMinutesSource;
  e2eeRequired?: boolean;
}
