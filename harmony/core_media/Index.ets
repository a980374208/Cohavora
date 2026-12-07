// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export { NativeSessionLifecycleDriver } from './src/main/ets/NativeSessionLifecycleDriver';
export { NativeMediaIntentDriver } from './src/main/ets/NativeMediaIntentDriver';
export { NativeRemoteControlSession } from './src/main/ets/NativeRemoteControlSession';
export {
  TOPIC_CHAT_DATA,
  ChatAttachmentCoordinatorBridge,
  ChatTransferSession
} from './src/main/ets/ChatAttachmentCoordinatorBridge';
export {
  DecodedAnnotationPacket,
  DecodedAnnotationV2Packet,
  AnnotationPacketCodec
} from './src/main/ets/AnnotationPacketCodec';
export {
  TOPIC_ANNOTATION,
  TOPIC_ANNOTATION_V1,
  TOPIC_ANNOTATION_V2,
  AnnotationSyncListener,
  AnnotationSyncBus
} from './src/main/ets/AnnotationSyncBus';
export {
  TOPIC_MODERATION,
  TOPIC_CONTROL,
  ModerationCommandType,
  ModerationPacket,
  StreamOperateEvent,
  MeetingModerationCodec
} from './src/main/ets/MeetingModerationCodec';
export { WhiteboardSnapshotParser } from './src/main/ets/WhiteboardSnapshotParser';
export { QosStatsTracker } from './src/main/ets/QosStatsTracker';
export {
  CrashEvidenceRecord,
  CrashEvidenceStore
} from './src/main/ets/CrashEvidenceStore';
export {
  MediaOperationCapabilities,
  DeviceCheckReport,
  PrejoinDeviceChecks,
  DiagnosticsSupport
} from './src/main/ets/DiagnosticsSupport';
export { LocalMeetingRecorder } from './src/main/ets/LocalMeetingRecorder';
export {
  NetworkPathListener,
  SystemNetworkMonitor
} from './src/main/ets/SystemNetworkMonitor';
export {
  AudioRouteKind,
  AudioRouteEndpoint,
  AudioRouteChangeListener,
  OhosAudioRouteController
} from './src/main/ets/OhosAudioRouteController';
export {
  AudioFocusCallbacks,
  OhosAudioFocusController
} from './src/main/ets/OhosAudioFocusController';
export { OhosFileExporter } from './src/main/ets/OhosFileExporter';
export {
  CameraCaptureDimensions,
  dimensionsForPreset,
  OhosCameraCapturer
} from './src/main/ets/OhosCameraCapturer';
export {
  ScreenShareFailureReason,
  ScreenShareOptions,
  resolveSharePresetOptions,
  createDefaultScreenShareOptions,
  OhosScreenShareManager
} from './src/main/ets/OhosScreenShareManager';
export {
  NativeXComponentController,
  NativeVideoXComponent
} from './src/main/ets/NativeVideoXComponent';
export {
  SpeechEngineBackend,
  SpeechTranscriptEvent,
  DictationVadConfig,
  DictationVadOutcome,
  SpeechWhisperFallbackOptions,
  SpeechWhisperConfig,
  SpeechTranscriptCallback,
  SpeechStatusCallback,
  SpeechAudioLevelCallback,
  DictationVadSegmenter,
  SpeechEngine
} from './src/main/ets/SpeechEngine';
export {
  TranscriptListener,
  LiveTranscriptAggregator
} from './src/main/ets/LiveTranscriptAggregator';
export {
  OhosOfflineMeetingSpeech,
  OfflineAsrCaptionEvent,
  OfflineSpeechReadyCallback
} from './src/main/ets/OhosOfflineMeetingSpeech';
export {
  RoomAgentTranslationConfig,
  RoomAgentTranslationJob,
  TranslationDeliveredCallback,
  TranslationDegradedCallback,
  MeetingCaptionTranslator,
  RoomAgentTranslationQueue,
  RoomCaptionAgentController
} from './src/main/ets/RoomCaptionAgentController';
export {
  StructuredMeetingMinutes,
  MinutesExportMeta,
  AiModelListResult,
  AiMinutesLlmOptions,
  AiModelFetchHandle,
  AiModelCatalogClient,
  MeetingMinutesHistoryStore,
  AiMeetingMinutes
} from './src/main/ets/AiMeetingMinutes';
export {
  ToolAvailabilityScope,
  AssistantToolMeta,
  AssistantMediaDeviceEntry,
  AssistantMediaDeviceSummary,
  PreparedAssistantAction,
  WriteActionPrepareOutcome,
  AssistantPolicyError,
  AssistantHostExecutor,
  AssistantToolDefinition,
  MeetingAssistantContextSnapshot,
  MeetingAssistantTools
} from './src/main/ets/MeetingAssistantTools';
export {
  AssistantTurnMessage,
  PersistedCopilotSession,
  PersistedCopilotState,
  AssistantConversationListener,
  MeetingAssistantSession
} from './src/main/ets/MeetingAssistantSession';
export {
  AppliedCustomHeaderFlags,
  AiModelCapabilitiesResolver,
  parseCustomHeaders,
  validateAndSanitizeCustomHeaders,
  findInvalidCustomHeaderLines,
  detectKeyEndpointMismatch,
  suggestedSpeechModelsForEndpoint,
  isNonChatModel,
  isAllowedSpeechEndpointUri,
  toHttpEquivalentUriString,
  isSameSpeechOrigin,
  resolveSpeechChatCompletionsUrl,
  resolveDashScopeMultimodalGenerationUrl,
  resolveModelsUrlWithProtocol
} from './src/main/ets/AiModelCapabilities';
export {
  TurnRole,
  StreamToolCall,
  ThinkingBlockPayload,
  TurnPayload,
  StreamDelta,
  StreamCompletedMessage,
  ThinkFilterOutput,
  StreamCancelHandle,
  ThinkTagStreamFilter,
  AiEndpointResolver,
  AiStreamingTransport
} from './src/main/ets/AiStreamingTransport';
export {
  MAX_RAW_IMAGE_BYTES,
  MAX_IMAGE_DIMENSION,
  MAX_ENCODED_IMAGE_BYTES,
  ImagePickProcessResult,
  processImageUri,
  pickAndProcessImages,
  AiImageAttachmentProcessor
} from './src/main/ets/AiImageAttachmentProcessor';
export { SpeechProbeAudio } from './src/main/ets/SpeechProbeAudio';
export {
  StreamingSpeechProtocol,
  SpeechWireProtocol,
  SpeechModelClass,
  SpeechModelClassification,
  SystemSpeechCapabilityStatus,
  StreamingSpeechPlan,
  StreamingSpeechConfig,
  StreamingSpeechResult,
  StreamingSpeechCallbacks,
  TranscribeAudioOptions,
  SpeechTranscriptionResult,
  WebSocketProbeOptions,
  TranscriptionProbeOptions,
  StreamingSpeechPlanner,
  StreamingSpeechSession,
  probeWebSocketEndpoint,
  VoiceSpeechSupport,
  VoiceSpeechSupport as VoiceInputSupport
} from './src/main/ets/StreamingSpeechClient';
export {
  AssistantVoiceStartOptions,
  MeetingPcmTapCallback,
  MeetingPcmTapBinder,
  VoiceInputStateListener,
  AssistantVoiceInputController
} from './src/main/ets/AssistantVoiceInput';
export { SafeAiHttpHelper } from './src/main/ets/SafeAiHttpHelper';
export {
  MeetingStateListener,
  WhiteboardSceneListener,
  QosUpdateListener,
  MeetingDisconnectNoticeListener,
  MeetingJoinParams,
  MeetingRoomEngine
} from './src/main/ets/MeetingRoomEngine';
