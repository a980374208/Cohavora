// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum ParticipantRole {
  HOST = 'host',
  CO_HOST = 'co_host',
  ATTENDEE = 'attendee'
}

export enum TileQuality {
  UNKNOWN = 'unknown',
  EXCELLENT = 'excellent',
  GOOD = 'good',
  POOR = 'poor',
  LOST = 'lost'
}

export interface ParticipantUiState {
  identity: string;
  displayName: string;
  faceUrl: string;
  role: ParticipantRole;
  isLocal: boolean;
  isSpeaking: boolean;
  audioLevel: number;
  micMuted: boolean;
  cameraEnabled: boolean;
  cameraTrackSid: string;
  screenShareEnabled: boolean;
  screenShareTrackSid: string;
  handRaised: boolean;
  quality: TileQuality;
  joinedAtMs: number;
  isSip?: boolean;
}

export interface ChatAttachmentMetadata {
  attachmentId: string;
  fileName: string;
  mimeType: string;
  sizeBytes: number;
  sha256Hex: string;
  localUri: string;
  thumbnailBase64: string;
}

export interface ChatMessage {
  messageId: string;
  senderIdentity: string;
  senderName: string;
  text: string;
  timestampMs: number;
  isLocal: boolean;
  attachment: ChatAttachmentMetadata | null;
  displayOrder: number;
  wireMessageId?: string;
  wireSeq?: number;
  isPrivate?: boolean;
  recipientIdentity?: string;
  recalled?: boolean;
  transferProgress?: number;
  transferFailed?: boolean;
}

// Engine snapshots are ordered by displayOrder and keep the newest 500 rows.
export function countNewRemoteMessages(messages: Array<ChatMessage>, after: number): number {
  let count: number = 0;
  for (let i: number = messages.length - 1; i >= 0; i--) {
    const message = messages[i];
    if (message.displayOrder <= after) break;
    if (!message.isLocal && message.recalled !== true) count++;
  }
  return count;
}

export interface TranscriptSegment {
  segmentId: string;
  /** Timeline row identity only. Publishing and translation requests use segmentId. */
  aggregationKey?: string;
  speakerIdentity: string;
  speakerName: string;
  text: string;
  language: string;
  isFinal: boolean;
  startTimeMs: number;
  endTimeMs: number;
  translatedText?: string;
  sourceText?: string;
  sourceLanguage?: string;
  isTranslated?: boolean;
  isLocal?: boolean;
}

export interface CaptionSettings {
  enabled: boolean;
  sourceLanguage: string;
  translationEnabled: boolean;
  targetLanguage: string;
  fontSizeSp: number;
}

export enum RecordingPhase {
  IDLE = 'idle',
  RECORDING = 'recording',
  PAUSED = 'paused',
  ERROR = 'error'
}

export interface RecordingStatus {
  phase: RecordingPhase;
  durationMs: number;
  bytesWritten: number;
  outputPath: string;
  errorMessage: string;
}

export interface MeetingSessionSummary {
  meetingId: string;
  meetingNumber: string;
  title: string;
  startedAtMs: number;
  endedAtMs: number;
  durationMs: number;
  participantCount: number;
  endReason: string;
}

export interface MeetingUiState {
  meetingId: string;
  meetingNumber: string;
  title: string;
  connected: boolean;
  reconnecting: boolean;
  reconnectAttempt: number;
  localIdentity: string;
  localRole: ParticipantRole;
  hostIdentity: string;
  micEnabled: boolean;
  cameraEnabled: boolean;
  screenShareEnabled: boolean;
  screenSharePaused: boolean;
  screenShareCapturedContentVisible: boolean;
  canParticipantsShareScreen: boolean;
  speakerEnabled: boolean;
  frontCamera: boolean;
  handRaised: boolean;
  allMutedByHost: boolean;
  e2eeEnabled: boolean;
  e2eeBackendAvailable: boolean;
  e2eeStatusText: string;
  e2eeRecoveryNeeded: boolean;
  activeShareParticipantId: string;
  activeShareTrackSid: string;
  pinnedParticipantId: string;
  spotlightParticipantId: string;
  waitingRoomCount: number;
  participants: Array<ParticipantUiState>;
  chatMessages: Array<ChatMessage>;
  transcripts: Array<TranscriptSegment>;
  captionSettings: CaptionSettings;
  recordingStatus: RecordingStatus;
  errorBanner: string;
  chatVersion?: number;
  participantsVersion?: number;
}

export function createInitialMeetingUiState(): MeetingUiState {
  return {
    meetingId: '',
    meetingNumber: '',
    title: '',
    connected: false,
    reconnecting: false,
    reconnectAttempt: 0,
    localIdentity: '',
    localRole: ParticipantRole.ATTENDEE,
    hostIdentity: '',
    micEnabled: false,
    cameraEnabled: false,
    screenShareEnabled: false,
    screenSharePaused: false,
    screenShareCapturedContentVisible: true,
    canParticipantsShareScreen: true,
    speakerEnabled: true,
    frontCamera: true,
    handRaised: false,
    allMutedByHost: false,
    e2eeEnabled: false,
    e2eeBackendAvailable: false,
    e2eeStatusText: '',
    e2eeRecoveryNeeded: false,
    activeShareParticipantId: '',
    activeShareTrackSid: '',
    pinnedParticipantId: '',
    spotlightParticipantId: '',
    waitingRoomCount: 0,
    participants: [],
    chatMessages: [],
    transcripts: [],
    captionSettings: {
      enabled: false,
      sourceLanguage: 'zh',
      translationEnabled: false,
      targetLanguage: 'en',
      fontSizeSp: 15
    },
    recordingStatus: {
      phase: RecordingPhase.IDLE,
      durationMs: 0,
      bytesWritten: 0,
      outputPath: '',
      errorMessage: ''
    },
    errorBanner: '',
    chatVersion: 0,
    participantsVersion: 0
  };
}

function cloneParticipantUiState(p: ParticipantUiState): ParticipantUiState {
  return {
    identity: p.identity,
    displayName: p.displayName,
    faceUrl: p.faceUrl,
    role: p.role,
    isLocal: p.isLocal,
    isSpeaking: p.isSpeaking,
    audioLevel: p.audioLevel,
    micMuted: p.micMuted,
    cameraEnabled: p.cameraEnabled,
    cameraTrackSid: p.cameraTrackSid,
    screenShareEnabled: p.screenShareEnabled,
    screenShareTrackSid: p.screenShareTrackSid,
    handRaised: p.handRaised,
    quality: p.quality,
    joinedAtMs: p.joinedAtMs,
    isSip: p.isSip === true
  };
}

function cloneChatAttachment(att: ChatAttachmentMetadata | null): ChatAttachmentMetadata | null {
  if (att === null) {
    return null;
  }
  return {
    attachmentId: att.attachmentId,
    fileName: att.fileName,
    mimeType: att.mimeType,
    sizeBytes: att.sizeBytes,
    sha256Hex: att.sha256Hex,
    localUri: att.localUri,
    thumbnailBase64: att.thumbnailBase64
  };
}

function cloneChatMessage(m: ChatMessage): ChatMessage {
  return {
    messageId: m.messageId,
    senderIdentity: m.senderIdentity,
    senderName: m.senderName,
    text: m.text,
    timestampMs: m.timestampMs,
    isLocal: m.isLocal,
    attachment: cloneChatAttachment(m.attachment),
    displayOrder: m.displayOrder,
    wireMessageId: m.wireMessageId,
    wireSeq: m.wireSeq,
    isPrivate: m.isPrivate,
    recipientIdentity: m.recipientIdentity,
    recalled: m.recalled,
    transferProgress: m.transferProgress,
    transferFailed: m.transferFailed
  };
}

export function cloneChatMessages(src: Array<ChatMessage>): Array<ChatMessage> {
  const chatCopy: Array<ChatMessage> = [];
  for (let i: number = 0; i < src.length; i++) {
    chatCopy.push(cloneChatMessage(src[i]));
  }
  return chatCopy;
}

export function cloneMeetingUiState(
  src: MeetingUiState,
  sharedChatMessages?: Array<ChatMessage>
): MeetingUiState {
  const participantsCopy: Array<ParticipantUiState> = [];
  for (let i: number = 0; i < src.participants.length; i++) {
    participantsCopy.push(cloneParticipantUiState(src.participants[i]));
  }
  const chatCopy: Array<ChatMessage> = sharedChatMessages !== undefined
    ? sharedChatMessages
    : cloneChatMessages(src.chatMessages);
  const transcriptsCopy: Array<TranscriptSegment> = src.transcripts.slice();
  return {
    meetingId: src.meetingId,
    meetingNumber: src.meetingNumber,
    title: src.title,
    connected: src.connected,
    reconnecting: src.reconnecting,
    reconnectAttempt: src.reconnectAttempt,
    localIdentity: src.localIdentity,
    localRole: src.localRole,
    hostIdentity: src.hostIdentity,
    micEnabled: src.micEnabled,
    cameraEnabled: src.cameraEnabled,
    screenShareEnabled: src.screenShareEnabled,
    screenSharePaused: src.screenSharePaused,
    screenShareCapturedContentVisible: src.screenShareCapturedContentVisible,
    canParticipantsShareScreen: src.canParticipantsShareScreen,
    speakerEnabled: src.speakerEnabled,
    frontCamera: src.frontCamera,
    handRaised: src.handRaised,
    allMutedByHost: src.allMutedByHost,
    e2eeEnabled: src.e2eeEnabled,
    e2eeBackendAvailable: src.e2eeBackendAvailable,
    e2eeStatusText: src.e2eeStatusText,
    e2eeRecoveryNeeded: src.e2eeRecoveryNeeded,
    activeShareParticipantId: src.activeShareParticipantId,
    activeShareTrackSid: src.activeShareTrackSid,
    pinnedParticipantId: src.pinnedParticipantId,
    spotlightParticipantId: src.spotlightParticipantId,
    waitingRoomCount: src.waitingRoomCount,
    participants: participantsCopy,
    chatMessages: chatCopy,
    transcripts: transcriptsCopy,
    captionSettings: {
      enabled: src.captionSettings.enabled,
      sourceLanguage: src.captionSettings.sourceLanguage,
      translationEnabled: src.captionSettings.translationEnabled,
      targetLanguage: src.captionSettings.targetLanguage,
      fontSizeSp: src.captionSettings.fontSizeSp
    },
    recordingStatus: {
      phase: src.recordingStatus.phase,
      durationMs: src.recordingStatus.durationMs,
      bytesWritten: src.recordingStatus.bytesWritten,
      outputPath: src.recordingStatus.outputPath,
      errorMessage: src.recordingStatus.errorMessage
    },
    errorBanner: src.errorBanner,
    chatVersion: src.chatVersion ?? 0,
    participantsVersion: src.participantsVersion ?? 0
  };
}

export enum VoiceInputPhase {
  IDLE = 'idle',
  LISTENING = 'listening',
  TRANSCRIBING = 'transcribing'
}

export enum VoiceInputTarget {
  LOBBY = 'lobby',
  MEETING = 'meeting'
}

export interface VoiceInputUiState {
  phase: VoiceInputPhase;
  target: VoiceInputTarget | '';
  partialText: string;
  audioLevel: number;
  backendLabel: string;
  errorMessage: string;
  committedSeq: number;
  committedText: string;
  committedTarget: VoiceInputTarget | '';
}

export function createIdleVoiceInputState(): VoiceInputUiState {
  return {
    phase: VoiceInputPhase.IDLE,
    target: '',
    partialText: '',
    audioLevel: 0,
    backendLabel: '',
    errorMessage: '',
    committedSeq: 0,
    committedText: '',
    committedTarget: ''
  };
}

function isAsciiAlphaNumChar(ch: string): boolean {
  if (ch.length === 0) {
    return false;
  }
  const code: number = ch.charCodeAt(0);
  return (
    (code >= 0x30 && code <= 0x39) ||
    (code >= 0x41 && code <= 0x5a) ||
    (code >= 0x61 && code <= 0x7a)
  );
}

function isAsciiPunctuationBoundary(ch: string): boolean {
  return ch === ',' || ch === '.' || ch === '!' || ch === '?' || ch === ';' || ch === ':';
}

export function appendVoiceInputText(
  existing: string,
  recognized: string,
  maxLength: number = 2000
): string {
  const cleanRecognized: string = recognized.trim();
  const safeMax: number = maxLength < 0 ? 0 : maxLength;
  if (cleanRecognized.length === 0 || safeMax <= 0) {
    return existing.slice(0, safeMax);
  }
  if (existing.trim().length === 0) {
    return cleanRecognized.slice(0, safeMax);
  }
  const trimmedEnd: string = existing.replace(/\s+$/g, '');
  if (trimmedEnd.length === 0) {
    return cleanRecognized.slice(0, safeMax);
  }
  const lastCh: string = trimmedEnd.charAt(trimmedEnd.length - 1);
  const firstCh: string = cleanRecognized.charAt(0);
  const needsSpace: boolean =
    (isAsciiAlphaNumChar(lastCh) && isAsciiAlphaNumChar(firstCh)) ||
    (isAsciiPunctuationBoundary(lastCh) && isAsciiAlphaNumChar(firstCh));
  const joined: string = needsSpace ? `${trimmedEnd} ${cleanRecognized}` : `${trimmedEnd}${cleanRecognized}`;
  return joined.slice(0, safeMax);
}
