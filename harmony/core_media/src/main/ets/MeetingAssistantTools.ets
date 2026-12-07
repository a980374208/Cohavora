// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON, util } from '@kit.ArkTS';
import {
  AppStrings,
  AppUpdateCheckPhase,
  AppUpdateUiState,
  ChatMessage,
  ContactUser,
  FriendRequestItem,
  FriendRequestStatus,
  GroupInfo,
  MeetingUiState,
  OrgDepartment,
  OrgMember,
  ParticipantUiState,
  QosMetricsSnapshot,
  ScheduledMeetingItem,
  TranscriptSegment,
  UserProfile,
  UserSettings
} from 'core_model';
import { JsonFieldReader, SafeLogRedactor } from 'core_network';

export interface AssistantToolDefinition {
  name: string;
  description: string;
  parametersJsonSchema: Object;
}

export type ToolAvailabilityScope = 'in_meeting' | 'lobby' | 'always';

export interface AssistantToolMeta {
  id: string;
  description: string;
  write: boolean;
  account: boolean;
  hostOnly: boolean;
  availability: ToolAvailabilityScope;
}

export interface AssistantMediaDeviceEntry {
  id: string;
  name: string;
  isDefault: boolean;
  kind?: string;
}

export interface AssistantMediaDeviceSummary {
  cameraFacing: string;
  audioRoute: string;
  availableRoutes: Array<string>;
  micEnabled: boolean;
  cameraEnabled: boolean;
  cameras?: Array<AssistantMediaDeviceEntry>;
  microphones?: Array<AssistantMediaDeviceEntry>;
  speakers?: Array<AssistantMediaDeviceEntry>;
  selectedCameraDeviceId?: string;
  selectedMicrophoneDeviceId?: string;
  selectedSpeakerDeviceId?: string;
  preferFrontCamera?: boolean;
  activeAudioRoute?: string;
}

export interface PreparedAssistantAction {
  id: string;
  toolId: string;
  preview: string;
  argsJson: string;
  toolCallId: string;
}

export interface WriteActionPrepareOutcome {
  action: PreparedAssistantAction | null;
  errorMessage: string;
}

export class AssistantPolicyError extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'AssistantPolicyError';
  }
}

interface RepeatRuleSpec {
  type: string;
  unit: string;
  interval: number;
  endSeconds: number;
  times: number;
  days: Array<number>;
  summary: string;
}

export interface AssistantHostExecutor {
  isInMeeting(): boolean;
  isHost(): boolean;
  areActionsAllowed(): boolean;
  areAccountToolsAllowed(): boolean;
  getMeetingState(): MeetingUiState;
  getSettings(): UserSettings;
  getProfile(): UserProfile | null;
  getScheduledMeetings(): Array<ScheduledMeetingItem>;
  getContacts(): Array<ContactUser>;
  isStarredContact(userId: string): boolean;
  getGroups(): Array<GroupInfo>;
  getDepartments(): Array<OrgDepartment>;
  getDeptMembers(deptId: string): Array<OrgMember>;
  getContactRequests(): Array<FriendRequestItem>;
  getAppUpdateUiState(): AppUpdateUiState;
  getMediaDeviceSummary(): AssistantMediaDeviceSummary;
  checkForUpdatesNow(): Promise<AppUpdateUiState>;
  executePreparedAction(toolId: string, argsJson: string): Promise<string>;
  isE2eeEnabled?: () => boolean;
  isE2eeContextAuthorized?: () => boolean;
  getQosSnapshot?: () => QosMetricsSnapshot;
  getRestrictedDeptIds?: () => Array<string>;
}

const MAX_RAW_TOOL_ARGS_LEN: number = 4096;
const MAX_STRING_FIELD_LEN: number = 4096;
const MAX_PARTICIPANTS_PAGE: number = 50;

const CONFIRM_PROMPT_SUFFIX: string =
  ' (requires user confirmation — call this tool directly to show the Confirm/Cancel prompt)';

const ALL_ASSISTANT_TOOLS: Array<AssistantToolMeta> = [
  // 17 Read-only tools
  { id: 'get_meeting_overview', description: 'Read current meeting status', write: false, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'list_participants', description: 'List current meeting participants', write: false, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'get_recent_chat', description: 'Read recent public meeting chat', write: false, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'get_recent_transcripts', description: 'Read recent meeting captions', write: false, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'get_telemetry_snapshot', description: 'Read projected network diagnostics', write: false, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'get_client_preferences', description: 'Read supported client preferences', write: false, account: false, hostOnly: false, availability: 'always' },
  { id: 'get_join_media_preferences', description: 'Read join microphone, camera and camera mirror preferences', write: false, account: false, hostOnly: false, availability: 'always' },
  { id: 'list_media_devices', description: 'List available camera, microphone, and speaker devices along with active route', write: false, account: false, hostOnly: false, availability: 'always' },
  { id: 'get_app_update_status', description: 'Read app version and current software update status', write: false, account: false, hostOnly: false, availability: 'always' },
  { id: 'check_for_updates', description: 'Trigger a software update check and return the current update status', write: false, account: false, hostOnly: false, availability: 'always' },
  { id: 'list_scheduled_meetings', description: 'List cached scheduled and ongoing meetings', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'get_scheduled_meeting_detail', description: 'Read a cached scheduled meeting by meeting_id', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'search_contacts', description: 'Search synced personal contacts and org members', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'list_contact_groups', description: 'List synced contact groups', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'list_org_departments', description: 'List enterprise organization departments and cached members', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'list_contact_requests', description: 'List pending or recent contact requests', write: false, account: true, hostOnly: false, availability: 'always' },
  { id: 'get_my_profile', description: 'Read the signed-in user profile and edit rules', write: false, account: true, hostOnly: false, availability: 'always' },

  // 18 Confirmable write tools
  { id: 'set_microphone_muted', description: 'Set your microphone mute state' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'set_camera_enabled', description: 'Set your camera enabled state' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'send_meeting_chat', description: 'Send public meeting chat message' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'control_collaboration_state', description: 'Stop sharing, set supported share quality, or open whiteboard' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'leave_meeting', description: 'Leave the meeting or, for host, end it for all' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'in_meeting' },
  { id: 'moderate_participants', description: 'Host only: mute all, request participant mic/camera, transfer host, remove participant, or update whiteboard permissions' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: true, availability: 'in_meeting' },
  { id: 'update_client_preferences', description: 'Update client preferences' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'always' },
  { id: 'set_join_media_preferences', description: 'Update join microphone, camera, camera mirror, or preferred front camera preferences' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'always' },
  { id: 'control_app_update', description: 'Download, install, or cancel client software update' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'always' },
  { id: 'join_or_start_meeting', description: 'Join an existing meeting by ID or start an instant quick meeting when in lobby' + CONFIRM_PROMPT_SUFFIX, write: true, account: false, hostOnly: false, availability: 'lobby' },
  { id: 'schedule_meeting', description: 'Schedule a new one-time or recurring meeting' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'update_scheduled_meeting', description: 'Update an existing scheduled meeting' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'cancel_scheduled_meeting', description: 'Cancel a scheduled meeting by meeting_id' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'manage_contact_group', description: 'Create, rename, reorder, or delete a contact group' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'update_contact_relation', description: 'Update a contact star, remark, block state, groups, or remove contact' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'manage_contact_request', description: 'Send, accept, or reject a contact request' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'update_my_profile', description: 'Update personal profile (nickname, email, phone, signature)' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' },
  { id: 'call_contact', description: 'Call a contact directly in the lobby or invite a contact into the active meeting' + CONFIRM_PROMPT_SUFFIX, write: true, account: true, hostOnly: false, availability: 'always' }
];

export class MeetingAssistantContextSnapshot {
  public readonly meetingState: MeetingUiState;

  constructor(meetingState: MeetingUiState) {
    this.meetingState = meetingState;
  }

  public getMeetingSummaryJson(isHostOverride?: boolean): string {
    const map: Record<string, Object> = {};
    const titleSafe: string = SafeLogRedactor.redactText(this.meetingState.title);
    const localId: string = this.meetingState.localIdentity.trim();
    const derivedIsHost: boolean = isHostOverride !== undefined
      ? isHostOverride
      : (localId.length > 0 && this.meetingState.hostIdentity === localId);
    map['meetingId'] = this.meetingState.meetingId;
    map['meetingNumber'] = this.meetingState.meetingNumber;
    map['title'] = titleSafe;
    map['meetingName'] = titleSafe;
    map['connected'] = this.meetingState.connected;
    map['e2eeEnabled'] = this.meetingState.e2eeEnabled;
    map['encryptedMeeting'] = this.meetingState.e2eeEnabled;
    map['participantCount'] = this.meetingState.participants.length;
    map['transcriptCount'] = this.meetingState.transcripts.length;
    map['chatCount'] = this.meetingState.chatMessages.length;
    map['micMuted'] = !this.meetingState.micEnabled;
    map['cameraEnabled'] = this.meetingState.cameraEnabled;
    map['screenSharing'] = this.meetingState.screenShareEnabled ||
      this.meetingState.activeShareTrackSid.trim().length > 0;
    map['isHost'] = derivedIsHost;
    return JSON.stringify(map);
  }

  public listParticipantsJson(): string {
    const people: Array<ParticipantUiState> = [];
    for (let i: number = 0; i < this.meetingState.participants.length; i++) {
      const p: ParticipantUiState = this.meetingState.participants[i];
      if (!p.identity.startsWith('lk-agent-')) {
        people.push(p);
      }
    }
    const capped: number = Math.min(people.length, MAX_PARTICIPANTS_PAGE);
    const out: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < capped; i++) {
      const p: ParticipantUiState = people[i];
      const safeId: string = SafeLogRedactor.redactText(p.identity);
      const safeName: string = SafeLogRedactor.redactText(p.displayName);
      const rec: Record<string, Object> = {};
      rec['identity'] = safeId;
      rec['userId'] = safeId;
      rec['displayName'] = safeName;
      rec['name'] = safeName;
      rec['role'] = p.role;
      rec['micMuted'] = p.micMuted;
      rec['cameraEnabled'] = p.cameraEnabled;
      rec['screenShareEnabled'] = p.screenShareEnabled;
      rec['isLocal'] = p.isLocal;
      rec['speaking'] = p.isSpeaking;
      out.push(rec);
    }
    const envelope: Record<string, Object> = {};
    envelope['totalCount'] = people.length;
    envelope['truncated'] = people.length > MAX_PARTICIPANTS_PAGE;
    envelope['participants'] = out;
    return JSON.stringify(envelope);
  }

  public getRecentTranscriptsJson(maxCount: number = 30): string {
    const segs: Array<TranscriptSegment> = this.meetingState.transcripts;
    const bounded: number = Math.min(Math.max(1, maxCount), 80);
    const start: number = Math.max(0, segs.length - bounded);
    const out: Array<Record<string, Object>> = [];
    for (let i: number = start; i < segs.length; i++) {
      const s: TranscriptSegment = segs[i];
      const rec: Record<string, Object> = {};
      rec['speaker'] = SafeLogRedactor.redactText(s.speakerName);
      rec['text'] = SafeLogRedactor.redactText(s.text);
      if (s.translatedText !== undefined && s.translatedText.length > 0) {
        rec['translatedText'] = SafeLogRedactor.redactText(s.translatedText);
      }
      rec['isFinal'] = s.isFinal;
      rec['timestampMs'] = s.endTimeMs;
      out.push(rec);
    }
    return JSON.stringify(out);
  }

  public getRecentChatJson(maxCount: number = 25): string {
    const msgs: Array<ChatMessage> = this.meetingState.chatMessages;
    const bounded: number = Math.min(Math.max(1, maxCount), 80);
    const start: number = Math.max(0, msgs.length - bounded);
    const out: Array<Record<string, Object>> = [];
    for (let i: number = start; i < msgs.length; i++) {
      const m: ChatMessage = msgs[i];
      if (m.recalled || m.isPrivate) {
        continue;
      }
      const rec: Record<string, Object> = {};
      rec['sender'] = SafeLogRedactor.redactText(m.senderName);
      rec['text'] = SafeLogRedactor.redactText(m.text);
      rec['timestampMs'] = m.timestampMs;
      out.push(rec);
    }
    return JSON.stringify(out);
  }
}

export class MeetingAssistantTools {
  public static findToolMeta(toolId: string): AssistantToolMeta | null {
    for (let i: number = 0; i < ALL_ASSISTANT_TOOLS.length; i++) {
      if (ALL_ASSISTANT_TOOLS[i].id === toolId) {
        return ALL_ASSISTANT_TOOLS[i];
      }
    }
    return null;
  }

  public static isWriteTool(toolId: string): boolean {
    const meta: AssistantToolMeta | null = MeetingAssistantTools.findToolMeta(toolId);
    return meta !== null && meta.write;
  }

  public static formatToolDisplayName(toolId: string): string {
    const clean: string = toolId.trim().split('_').join(' ');
    return clean.length > 0 ? clean : 'tool';
  }

  public static summarizeToolResult(rawJson: string): string {
    const redacted: string = SafeLogRedactor.redactText(rawJson).trim();
    if (redacted.length <= 140) {
      return redacted;
    }
    return redacted.slice(0, 137) + '...';
  }

  public static isE2eeBlocked(
    executor: AssistantHostExecutor,
    e2eeAuthorizedOverride?: boolean
  ): boolean {
    if (!executor.isInMeeting()) {
      return false;
    }
    const execE2ee: boolean | undefined = executor.isE2eeEnabled?.();
    const e2eeEnabled: boolean = execE2ee !== undefined
      ? execE2ee
      : executor.getMeetingState().e2eeEnabled;
    if (!e2eeEnabled) {
      return false;
    }
    if (e2eeAuthorizedOverride !== undefined) {
      return !e2eeAuthorizedOverride;
    }
    const execAuth: boolean | undefined = executor.isE2eeContextAuthorized?.();
    const e2eeAuthorized: boolean = execAuth !== undefined ? execAuth : false;
    return !e2eeAuthorized;
  }

  public static isToolAllowed(
    meta: AssistantToolMeta,
    executor: AssistantHostExecutor,
    e2eeAuthorizedOverride?: boolean
  ): boolean {
    const inMeeting: boolean = executor.isInMeeting();
    if (meta.availability === 'in_meeting' && !inMeeting) {
      return false;
    }
    if (meta.availability === 'lobby' && inMeeting) {
      return false;
    }
    if (MeetingAssistantTools.isE2eeBlocked(executor, e2eeAuthorizedOverride)) {
      if (meta.availability === 'in_meeting' || meta.id === 'call_contact') {
        return false;
      }
    }
    if (meta.write && !executor.areActionsAllowed()) {
      return false;
    }
    if (meta.hostOnly && (!executor.isHost() || !inMeeting)) {
      return false;
    }
    if (meta.account && !executor.areAccountToolsAllowed()) {
      return false;
    }
    return true;
  }

  public static buildOpenAiToolDescriptorsForExecutor(
    executor: AssistantHostExecutor,
    allowWrites: boolean = true,
    e2eeAuthorizedOverride?: boolean
  ): Array<Record<string, Object>> {
    const out: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < ALL_ASSISTANT_TOOLS.length; i++) {
      const meta: AssistantToolMeta = ALL_ASSISTANT_TOOLS[i];
      if (meta.write && !allowWrites) {
        continue;
      }
      if (!MeetingAssistantTools.isToolAllowed(meta, executor, e2eeAuthorizedOverride)) {
        continue;
      }
      out.push(MeetingAssistantTools.buildToolDescriptor(meta));
    }
    return out;
  }

  public static buildOpenAiToolDescriptors(): Array<Record<string, Object>> {
    const out: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < ALL_ASSISTANT_TOOLS.length; i++) {
      out.push(MeetingAssistantTools.buildToolDescriptor(ALL_ASSISTANT_TOOLS[i]));
    }
    return out;
  }

  public static executeToolCall(
    toolName: string,
    snapshot: MeetingAssistantContextSnapshot
  ): string {
    if (toolName === 'get_meeting_overview') {
      return snapshot.getMeetingSummaryJson();
    }
    if (toolName === 'list_participants' || toolName === 'list_meeting_participants') {
      return snapshot.listParticipantsJson();
    }
    if (toolName === 'get_recent_transcripts') {
      return snapshot.getRecentTranscriptsJson();
    }
    if (toolName === 'get_recent_chat' || toolName === 'get_recent_chat_messages') {
      return snapshot.getRecentChatJson();
    }
    return '{"error":"Unknown or host-bound meeting assistant tool"}';
  }

  public static async executeReadTool(
    toolId: string,
    rawArgsJson: string,
    executor: AssistantHostExecutor,
    e2eeAuthorizedOverride?: boolean
  ): Promise<string> {
    const meta: AssistantToolMeta | null = MeetingAssistantTools.findToolMeta(toolId);
    if (meta === null) {
      return JSON.stringify({ error: `Unknown tool: ${toolId}` });
    }
    if (!MeetingAssistantTools.isToolAllowed(meta, executor, e2eeAuthorizedOverride)) {
      return JSON.stringify({ error: `Tool unavailable in current scope: ${toolId}` });
    }
    if (rawArgsJson.length > MAX_RAW_TOOL_ARGS_LEN) {
      return JSON.stringify({ error: 'Tool arguments exceed 4096 character limit' });
    }
    const trimmedRaw: string = rawArgsJson.trim();
    let args: Record<string, Object> = {};
    if (trimmedRaw.length > 0) {
      const parsed: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmedRaw);
      if (parsed === null) {
        return JSON.stringify({ error: 'Tool arguments must be a JSON object' });
      }
      args = parsed;
    }

    try {
      const snapshot: MeetingAssistantContextSnapshot = new MeetingAssistantContextSnapshot(
        executor.getMeetingState()
      );

      if (toolId === 'get_meeting_overview') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        return snapshot.getMeetingSummaryJson(executor.isHost());
      }
      if (toolId === 'list_participants') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        return snapshot.listParticipantsJson();
      }
      if (toolId === 'get_recent_chat') {
        MeetingAssistantTools.assertOnlyKeys(args, ['limit']);
        const limit: number = MeetingAssistantTools.optionalBoundedInt(args, 'limit', 25, 1, 50);
        return snapshot.getRecentChatJson(limit);
      }
      if (toolId === 'get_recent_transcripts') {
        MeetingAssistantTools.assertOnlyKeys(args, ['limit']);
        const limit: number = MeetingAssistantTools.optionalBoundedInt(args, 'limit', 30, 1, 50);
        return snapshot.getRecentTranscriptsJson(limit);
      }
      if (toolId === 'get_telemetry_snapshot') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        const m: MeetingUiState = executor.getMeetingState();
        const rec: Record<string, Object> = {};
        rec['connected'] = m.connected;
        rec['reconnecting'] = m.reconnecting;
        rec['reconnectAttempt'] = m.reconnectAttempt;
        rec['e2eeEnabled'] = m.e2eeEnabled;
        rec['e2eeStatusText'] = m.e2eeStatusText;
        rec['participantCount'] = m.participants.length;
        rec['speechEnabled'] = m.captionSettings.enabled;
        rec['screenShareEnabled'] = m.screenShareEnabled;
        const qos: QosMetricsSnapshot | undefined = executor.getQosSnapshot?.();
        if (qos !== undefined) {
          rec['rttMs'] = qos.rttMs;
          rec['jitterMs'] = qos.jitterMs;
          rec['packetLossPct'] = qos.packetLossPct;
          rec['outboundBitrateKbps'] = qos.outboundBitrateKbps;
          rec['inboundBitrateKbps'] = qos.inboundBitrateKbps;
          rec['availableSendBitrateKbps'] = qos.availableSendBitrateKbps;
          rec['encodeFps'] = qos.encodeFps;
          rec['decodeFps'] = qos.decodeFps;
          rec['qosTier'] = qos.tier;
        }
        return JSON.stringify(rec);
      }
      if (toolId === 'get_client_preferences') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        const s: UserSettings = executor.getSettings();
        const rec: Record<string, Object> = {};
        rec['appearanceMode'] = s.appearanceMode;
        rec['appLanguage'] = s.appLanguage;
        rec['videoEncoderMode'] = s.videoEncoderMode;
        rec['videoCodecPreference'] = s.videoCodecPreference;
        rec['videoQuality'] = s.videoQuality;
        rec['enableMicrophoneOnJoin'] = s.defaultMicOn;
        rec['enableCameraOnJoin'] = s.defaultCameraOn;
        rec['cameraMirror'] = s.mirrorLocalCamera;
        rec['preferFrontCamera'] = s.preferFrontCamera;
        rec['keepScreenOnInMeeting'] = s.keepScreenOnInMeeting;
        rec['e2eeDefault'] = s.e2eeEnabled;
        rec['asrEngineMode'] = s.asrEngineMode;
        rec['copilotAutoCaptions'] = s.copilotAutoCaptions;
        rec['copilotTranslateEnabled'] = s.copilotTranslateEnabled;
        rec['copilotTranslateTargetLang'] = s.copilotTranslateTargetLang;
        rec['copilotAutoMinutes'] = s.copilotAutoMinutes;
        rec['copilotAllowActions'] = s.copilotAllowActions;
        rec['copilotAllowAccountTools'] = s.copilotAllowAccountTools;
        rec['aiChatMode'] = s.aiChatMode;
        rec['captionDisplayMode'] = s.captionDisplayMode;
        rec['translationWorkingMode'] = s.translationWorkingMode;
        return JSON.stringify(rec);
      }
      if (toolId === 'get_join_media_preferences') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        const s: UserSettings = executor.getSettings();
        const rec: Record<string, Object> = {};
        rec['autoMicOnJoin'] = s.defaultMicOn;
        rec['autoCamOnJoin'] = s.defaultCameraOn;
        rec['enable_microphone_on_join'] = s.defaultMicOn;
        rec['defaultMutedOnJoin'] = !s.defaultMicOn;
        rec['enable_camera_on_join'] = s.defaultCameraOn;
        rec['cam_mirror'] = s.mirrorLocalCamera;
        rec['prefer_front_camera'] = s.preferFrontCamera;
        return JSON.stringify(rec);
      }
      if (toolId === 'list_media_devices') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        return JSON.stringify(MeetingAssistantTools.formatMediaDevicesResult(
          executor.getMediaDeviceSummary(),
          executor.getSettings()
        ));
      }
      if (toolId === 'get_app_update_status') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        return JSON.stringify(executor.getAppUpdateUiState());
      }
      if (toolId === 'check_for_updates') {
        MeetingAssistantTools.assertOnlyKeys(args, []);
        const updated: AppUpdateUiState = await executor.checkForUpdatesNow();
        return JSON.stringify(updated);
      }
      if (toolId === 'list_scheduled_meetings') {
        MeetingAssistantTools.assertOnlyKeys(args, ['limit']);
        const limit: number = MeetingAssistantTools.optionalBoundedInt(args, 'limit', 20, 1, 50);
        const list: Array<ScheduledMeetingItem> = executor.getScheduledMeetings().slice(0, limit);
        const rows: Array<Record<string, Object>> = [];
        for (let i: number = 0; i < list.length; i++) {
          const m: ScheduledMeetingItem = list[i];
          const row: Record<string, Object> = {};
          row['meetingId'] = m.meetingId;
          row['meetingNumber'] = m.meetingNumber;
          row['title'] = SafeLogRedactor.redactText(m.title);
          row['status'] = m.status;
          row['startTimeMs'] = m.startTimeMs;
          row['durationMinutes'] = m.durationMinutes;
          row['e2eeRequired'] = m.e2eeRequired === true;
          row['repeatType'] = m.repeatType ?? 'None';
          rows.push(row);
        }
        return JSON.stringify(rows);
      }
      if (toolId === 'get_scheduled_meeting_detail') {
        MeetingAssistantTools.assertOnlyKeys(args, ['meeting_id']);
        const id: string = MeetingAssistantTools.requireTextArg(args, 'meeting_id', 128, false);
        const list: Array<ScheduledMeetingItem> = executor.getScheduledMeetings();
        for (let i: number = 0; i < list.length; i++) {
          if (list[i].meetingId === id || list[i].meetingNumber === id) {
            return JSON.stringify(list[i]);
          }
        }
        return JSON.stringify({ error: 'Scheduled meeting not found' });
      }
      if (toolId === 'search_contacts') {
        MeetingAssistantTools.assertOnlyKeys(
          args,
          ['query', 'limit', 'favorites_only', 'group_id', 'group_name', 'dept_id']
        );
        return MeetingAssistantTools.executeSearchContacts(args, executor);
      }
      if (toolId === 'list_contact_groups') {
        MeetingAssistantTools.assertOnlyKeys(args, ['include_members']);
        const includeMembers: boolean = MeetingAssistantTools.optionalBoolArg(args, 'include_members', true);
        return JSON.stringify(MeetingAssistantTools.formatContactGroupsResult(executor, includeMembers));
      }
      if (toolId === 'list_org_departments') {
        MeetingAssistantTools.assertOnlyKeys(args, ['dept_id', 'dept_name']);
        const deptId: string = MeetingAssistantTools.optionalTextArg(args, 'dept_id', 128);
        const deptName: string = MeetingAssistantTools.optionalTextArg(args, 'dept_name', 128);
        return JSON.stringify(MeetingAssistantTools.formatOrgDepartmentsResult(executor, deptId, deptName));
      }
      if (toolId === 'list_contact_requests') {
        MeetingAssistantTools.assertOnlyKeys(args, ['status', 'direction']);
        const statusFilter: string = MeetingAssistantTools.optionalTextArg(args, 'status', 24, 'all').toLowerCase();
        const dirFilter: string = MeetingAssistantTools.optionalTextArg(args, 'direction', 24, 'all').toLowerCase();
        if (['all', 'pending', 'accepted', 'rejected'].indexOf(statusFilter) < 0) {
          return JSON.stringify({ error: 'Invalid status filter' });
        }
        if (['all', 'incoming', 'outgoing'].indexOf(dirFilter) < 0) {
          return JSON.stringify({ error: 'Invalid direction filter' });
        }
        const selfId: string = executor.getProfile()?.userId.trim() ?? '';
        const allReqs: Array<FriendRequestItem> = executor.getContactRequests();
        const filtered: Array<Record<string, Object>> = [];
        for (let i: number = 0; i < allReqs.length && filtered.length < MAX_PARTICIPANTS_PAGE; i++) {
          const r: FriendRequestItem = allReqs[i];
          const statusStr: string = r.handleResult === FriendRequestStatus.ACCEPTED
            ? 'accepted'
            : (r.handleResult === FriendRequestStatus.REJECTED ? 'rejected' : 'pending');
          const directionStr: string = (selfId.length > 0 && r.fromUserId === selfId && r.toUserId !== selfId)
            ? 'outgoing'
            : 'incoming';
          if ((statusFilter === 'all' || statusStr === statusFilter) && (dirFilter === 'all' || directionStr === dirFilter)) {
            const row: Record<string, Object> = {};
            row['requestId'] = r.requestId;
            row['direction'] = directionStr;
            row['status'] = statusStr;
            row['fromUserId'] = SafeLogRedactor.redactText(r.fromUserId);
            row['toUserId'] = SafeLogRedactor.redactText(r.toUserId);
            row['peerName'] = SafeLogRedactor.redactText(r.fromNickname);
            row['greeting'] = SafeLogRedactor.redactText(r.reqMsg);
            row['createdAtMs'] = r.createdAtMs;
            filtered.push(row);
          }
        }
        const envelope: Record<string, Object> = {};
        envelope['totalCount'] = filtered.length;
        envelope['requests'] = filtered;
        return JSON.stringify(envelope);
      }
      if (toolId === 'get_my_profile') {
        MeetingAssistantTools.assertOnlyKeys(args, ['refresh']);
        MeetingAssistantTools.optionalBoolArg(args, 'refresh', false);
        const p: UserProfile | null = executor.getProfile();
        if (p === null) {
          return JSON.stringify({ error: 'Profile not loaded' });
        }
        const rec: Record<string, Object> = {};
        rec['userId'] = SafeLogRedactor.redactText(p.userId);
        rec['nickname'] = SafeLogRedactor.redactText(p.nickname);
        rec['faceUrl'] = SafeLogRedactor.redactText(p.faceUrl);
        rec['phoneNumber'] = SafeLogRedactor.redactText(p.phoneNumber);
        rec['phone'] = SafeLogRedactor.redactText(p.phoneNumber);
        rec['email'] = SafeLogRedactor.redactText(p.email);
        rec['departmentName'] = SafeLogRedactor.redactText(p.departmentName);
        rec['position'] = SafeLogRedactor.redactText(p.position);
        rec['jobTitle'] = SafeLogRedactor.redactText(p.position);
        rec['signature'] = SafeLogRedactor.redactText(p.signature ?? '');
        rec['personalMeetingId'] = SafeLogRedactor.redactText(p.personalMeetingId ?? '');
        const editRules: Record<string, Object> = {};
        editRules['editableFields'] = ['nickname', 'email', 'phone', 'signature'];
        editRules['employeeNoEditable'] = false;
        editRules['jobTitleEditableBySelf'] = false;
        rec['editRules'] = editRules;
        return JSON.stringify(rec);
      }
      return JSON.stringify({ error: `Tool not readable: ${toolId}` });
    } catch (err) {
      const msg: string = err instanceof Error ? err.message : String(err);
      return JSON.stringify({ ok: false, error: SafeLogRedactor.redactText(msg).slice(0, 256) });
    }
  }

  public static prepareWriteAction(
    toolId: string,
    rawArgsJson: string,
    toolCallId: string,
    executor: AssistantHostExecutor,
    e2eeAuthorizedOverride?: boolean
  ): PreparedAssistantAction | null {
    return MeetingAssistantTools.prepareWriteActionWithReason(
      toolId,
      rawArgsJson,
      toolCallId,
      executor,
      e2eeAuthorizedOverride
    ).action;
  }

  public static prepareWriteActionWithReason(
    toolId: string,
    rawArgsJson: string,
    toolCallId: string,
    executor: AssistantHostExecutor,
    e2eeAuthorizedOverride?: boolean
  ): WriteActionPrepareOutcome {
    const meta: AssistantToolMeta | null = MeetingAssistantTools.findToolMeta(toolId);
    if (
      meta === null ||
      !meta.write ||
      !MeetingAssistantTools.isToolAllowed(meta, executor, e2eeAuthorizedOverride)
    ) {
      return {
        action: null,
        errorMessage: AppStrings.currentLanguageCode() === 'en'
          ? 'Action is unavailable in the current state.'
          : '当前状态下无法执行该操作。'
      };
    }
    if (rawArgsJson.length > MAX_RAW_TOOL_ARGS_LEN) {
      return {
        action: null,
        errorMessage: AppStrings.currentLanguageCode() === 'en'
          ? 'Tool arguments exceed 4096 character limit.'
          : '工具参数超过 4096 字符上限。'
      };
    }
    const args: Record<string, Object> | null = JsonFieldReader.parseRecord(rawArgsJson);
    if (args === null) {
      return {
        action: null,
        errorMessage: AppStrings.currentLanguageCode() === 'en'
          ? 'Invalid JSON arguments.'
          : '工具参数不是有效的 JSON 对象。'
      };
    }

    try {
      const prepared: PreparedAssistantAction = MeetingAssistantTools.buildValidatedWriteAction(
        toolId,
        args,
        toolCallId,
        executor
      );
      return { action: prepared, errorMessage: '' };
    } catch (err) {
      const rawMsg: string = err instanceof Error ? err.message : String(err);
      return {
        action: null,
        errorMessage: SafeLogRedactor.redactText(rawMsg).slice(0, 256)
      };
    }
  }

  private static buildValidatedWriteAction(
    toolId: string,
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    const inMeeting: boolean = executor.isInMeeting();
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const norm: Record<string, Object> = {};
    let preview: string = '';

    if (toolId === 'set_microphone_muted') {
      MeetingAssistantTools.assertOnlyKeys(args, ['muted']);
      const muted: boolean = MeetingAssistantTools.requireBoolArg(args, 'muted');
      norm['muted'] = muted;
      preview = muted
        ? (isEn ? 'Mute your microphone' : '将您的麦克风静音')
        : (isEn ? 'Unmute your microphone' : '取消您的麦克风静音');
    } else if (toolId === 'set_camera_enabled') {
      MeetingAssistantTools.assertOnlyKeys(args, ['enabled']);
      const enabled: boolean = MeetingAssistantTools.requireBoolArg(args, 'enabled');
      norm['enabled'] = enabled;
      preview = enabled
        ? (isEn ? 'Turn your camera ON' : '开启您的摄像头')
        : (isEn ? 'Turn your camera OFF' : '关闭您的摄像头');
    } else if (toolId === 'send_meeting_chat') {
      MeetingAssistantTools.assertOnlyKeys(args, ['message']);
      const message: string = MeetingAssistantTools.requireTextArg(args, 'message', 1000, true);
      norm['message'] = message;
      const safeSnippet: string = SafeLogRedactor.redactText(message.slice(0, 160));
      preview = isEn ? `Send public meeting chat: ${safeSnippet}` : `发送全员聊天消息：${safeSnippet}`;
    } else if (toolId === 'control_collaboration_state') {
      const act: string = MeetingAssistantTools.requireTextArg(args, 'action', 48, false).toLowerCase();
      if (act === 'stop_screen_share') {
        MeetingAssistantTools.assertOnlyKeys(args, ['action']);
        norm['action'] = act;
        preview = isEn ? 'Stop active screen sharing' : '停止当前屏幕共享';
      } else if (act === 'activate_whiteboard') {
        MeetingAssistantTools.assertOnlyKeys(args, ['action']);
        norm['action'] = act;
        preview = isEn ? 'Open collaborative whiteboard' : '打开协作白板';
      } else if (act === 'set_screen_share_quality') {
        MeetingAssistantTools.assertOnlyKeys(args, ['action', 'resolution', 'fps']);
        const res: string = MeetingAssistantTools.requireTextArg(args, 'resolution', 16, false).toLowerCase();
        const fps: number = MeetingAssistantTools.requireExactIntArg(args, 'fps');
        if (!((res === '1080p' && fps === 30) || (res === '1440p' && fps === 20))) {
          throw new AssistantPolicyError(isEn ? 'Unsupported screen share quality preset.' : '不支持的屏幕共享画质预设。');
        }
        norm['action'] = act;
        norm['resolution'] = res;
        norm['fps'] = fps;
        preview = isEn
          ? `Set screen share quality to ${res} ${fps}fps`
          : `调整屏幕共享画质为 ${res} ${fps}fps`;
      } else {
        throw new AssistantPolicyError(isEn ? 'Unsupported collaboration action.' : '不支持的协作控制动作。');
      }
    } else if (toolId === 'leave_meeting') {
      MeetingAssistantTools.assertOnlyKeys(args, ['end_for_all']);
      const endAll: boolean = MeetingAssistantTools.optionalBoolArg(args, 'end_for_all', false);
      if (endAll && !executor.isHost()) {
        throw new AssistantPolicyError(isEn ? 'Only the host can end the meeting for everyone.' : '仅主持人可结束全员会议。');
      }
      norm['end_for_all'] = endAll;
      preview = endAll
        ? (isEn ? 'End the meeting for all participants' : '为所有参会者结束本场会议')
        : (isEn ? 'Leave the current meeting' : '离开当前会议');
    } else if (toolId === 'moderate_participants') {
      if (!executor.isHost() || !inMeeting) {
        throw new AssistantPolicyError(isEn ? 'Host moderation is only available to the host in a meeting.' : '仅主持人可在会议中执行管控操作。');
      }
      const act: string = MeetingAssistantTools.requireTextArg(args, 'action', 48, false).toLowerCase();
      norm['action'] = act;
      if (act === 'mute_all') {
        MeetingAssistantTools.assertOnlyKeys(args, ['action', 'muted', 'allow_self_unmute']);
        const muted: boolean = MeetingAssistantTools.optionalBoolArg(args, 'muted', true);
        const allowSelf: boolean = MeetingAssistantTools.optionalBoolArg(args, 'allow_self_unmute', true);
        norm['muted'] = muted;
        norm['allow_self_unmute'] = allowSelf;
        const allowLabel: string = MeetingAssistantTools.yesNoLabel(allowSelf);
        preview = muted
          ? AppStrings.format('tool_preview_moderate_mute_all', allowLabel)
          : (isEn ? 'Ask all participants to unmute' : '取消全体静音限制');
      } else if (act === 'whiteboard_access') {
        MeetingAssistantTools.assertOnlyKeys(args, ['action', 'whiteboard_locked', 'whiteboard_writers_open']);
        const hasLocked: boolean = args['whiteboard_locked'] !== undefined && args['whiteboard_locked'] !== null;
        const hasOpen: boolean = args['whiteboard_writers_open'] !== undefined && args['whiteboard_writers_open'] !== null;
        if (!hasLocked && !hasOpen) {
          throw new AssistantPolicyError(isEn ? 'whiteboard_locked or whiteboard_writers_open is required.' : '请至少指定白板锁定或协作写入开关。');
        }
        const descParts: Array<string> = [];
        if (hasLocked) {
          const locked: boolean = MeetingAssistantTools.requireBoolArg(args, 'whiteboard_locked');
          norm['whiteboard_locked'] = locked;
          descParts.push(locked ? (isEn ? 'Locked' : '已锁定') : (isEn ? 'Unlocked' : '已解锁'));
        }
        if (hasOpen) {
          const writersOpen: boolean = MeetingAssistantTools.requireBoolArg(args, 'whiteboard_writers_open');
          norm['whiteboard_writers_open'] = writersOpen;
          descParts.push(writersOpen ? (isEn ? 'All can draw' : '允许成员批注') : (isEn ? 'Host only' : '仅主持人批注'));
        }
        const wbTargetLabel: string = isEn ? 'All participants' : '全体参会者';
        preview = AppStrings.format('tool_preview_moderate_whiteboard', wbTargetLabel, descParts.join(' / '));
      } else if (
        act === 'set_participant_mic' ||
        act === 'set_participant_camera' ||
        act === 'transfer_host' ||
        act === 'kick_participant'
      ) {
        const targetId: string = MeetingAssistantTools.requireTextArg(args, 'target_user_id', 128, false);
        if (targetId.startsWith('lk-agent-')) {
          throw new AssistantPolicyError(AppStrings.get('tool_err_cannot_moderate_agent'));
        }
        const meetingState: MeetingUiState = executor.getMeetingState();
        const selfUserId: string = executor.getProfile()?.userId.trim() ?? '';
        const localIdentity: string = meetingState.localIdentity.trim();
        if ((selfUserId.length > 0 && targetId === selfUserId) || (localIdentity.length > 0 && targetId === localIdentity)) {
          throw new AssistantPolicyError(AppStrings.get('tool_err_cannot_moderate_self'));
        }
        let targetParticipant: ParticipantUiState | null = null;
        for (let i: number = 0; i < meetingState.participants.length; i++) {
          if (meetingState.participants[i].identity === targetId) {
            targetParticipant = meetingState.participants[i];
            break;
          }
        }
        if (targetParticipant === null) {
          throw new AssistantPolicyError(AppStrings.get('tool_err_participant_not_in_room'));
        }
        if (targetParticipant.isLocal) {
          throw new AssistantPolicyError(AppStrings.get('tool_err_cannot_moderate_self'));
        }
        const displayName: string = SafeLogRedactor.redactText(
          targetParticipant.displayName.trim().length > 0 ? targetParticipant.displayName.trim() : targetId
        );
        norm['target_user_id'] = targetId;
        norm['display_name'] = displayName;
        if (act === 'set_participant_mic') {
          MeetingAssistantTools.assertOnlyKeys(args, ['action', 'target_user_id', 'enabled']);
          const enabled: boolean = MeetingAssistantTools.requireBoolArg(args, 'enabled');
          norm['enabled'] = enabled;
          preview = enabled
            ? (isEn ? `Ask ${displayName} to unmute microphone` : `邀请参会者 ${displayName} 开启麦克风`)
            : (isEn ? `Mute microphone for ${displayName}` : `将参会者 ${displayName} 静音`);
        } else if (act === 'set_participant_camera') {
          MeetingAssistantTools.assertOnlyKeys(args, ['action', 'target_user_id', 'enabled']);
          const enabled: boolean = MeetingAssistantTools.requireBoolArg(args, 'enabled');
          norm['enabled'] = enabled;
          preview = AppStrings.format(
            enabled ? 'tool_preview_moderate_camera_on' : 'tool_preview_moderate_camera_off',
            displayName
          );
        } else if (act === 'transfer_host') {
          MeetingAssistantTools.assertOnlyKeys(args, ['action', 'target_user_id']);
          preview = isEn
            ? `Transfer host role to ${displayName}`
            : `将主持人权限移交给 ${displayName}`;
        } else {
          MeetingAssistantTools.assertOnlyKeys(args, ['action', 'target_user_id', 'reason']);
          const reason: string = MeetingAssistantTools.optionalTextArg(args, 'reason', 128);
          if (reason.length > 0) {
            norm['reason'] = reason;
          }
          const safeReasonSuffix: string = reason.length > 0
            ? (isEn ? ` (reason: ${SafeLogRedactor.redactText(reason)})` : `（原因：${SafeLogRedactor.redactText(reason)}）`)
            : '';
          preview = AppStrings.format('tool_preview_moderate_kick', displayName, safeReasonSuffix);
        }
      } else {
        throw new AssistantPolicyError(isEn ? 'Unsupported moderation action.' : '不支持的参会者管控动作。');
      }
    } else if (toolId === 'update_client_preferences') {
      const outcome: PreparedAssistantAction = MeetingAssistantTools.prepareUpdatePreferences(
        args,
        toolCallId,
        executor
      );
      return outcome;
    } else if (toolId === 'set_join_media_preferences') {
      return MeetingAssistantTools.prepareSetJoinMediaPreferences(args, toolCallId, executor);
    } else if (toolId === 'control_app_update') {
      MeetingAssistantTools.assertOnlyKeys(args, ['action']);
      const act: string = MeetingAssistantTools.requireTextArg(args, 'action', 16, false).toLowerCase();
      if (act !== 'download' && act !== 'install' && act !== 'cancel') {
        throw new AssistantPolicyError(isEn ? 'Unsupported app update action.' : '不支持的应用更新操作。');
      }
      if (act === 'install' && (inMeeting || executor.getMeetingState().connected)) {
        throw new AssistantPolicyError(AppStrings.get('tool_err_update_blocked_in_meeting'));
      }
      const updateState: AppUpdateUiState = executor.getAppUpdateUiState();
      if (updateState.phase === AppUpdateCheckPhase.ERROR && act !== 'cancel' && updateState.info === null) {
        throw new AssistantPolicyError(updateState.errorMessage.trim().length > 0
          ? updateState.errorMessage
          : (isEn ? 'Update package is unavailable.' : '暂无可用的更新包。'));
      }
      const ver: string = updateState.info !== null && updateState.info.latestVersionName.trim().length > 0
        ? SafeLogRedactor.redactText(updateState.info.latestVersionName.trim())
        : '';
      norm['action'] = act;
      if (act === 'download') {
        preview = ver.length > 0
          ? (isEn ? `Download app update v${ver}` : `下载客户端更新 v${ver}`)
          : (isEn ? 'Download latest app update' : '下载最新客户端更新');
      } else if (act === 'install') {
        preview = ver.length > 0
          ? (isEn ? `Install app update v${ver}` : `安装客户端更新 v${ver}`)
          : (isEn ? 'Install downloaded app update' : '安装已下载的客户端更新');
      } else {
        preview = isEn ? 'Cancel ongoing app update download' : '取消正在进行的更新下载';
      }
    } else if (toolId === 'join_or_start_meeting') {
      return MeetingAssistantTools.prepareJoinOrStartMeeting(args, toolCallId, executor);
    } else if (toolId === 'schedule_meeting' || toolId === 'update_scheduled_meeting') {
      return MeetingAssistantTools.prepareScheduleMeeting(
        toolId,
        args,
        toolCallId,
        executor,
        toolId === 'update_scheduled_meeting'
      );
    } else if (toolId === 'cancel_scheduled_meeting') {
      MeetingAssistantTools.assertOnlyKeys(args, ['meeting_id', 'title']);
      const meetingId: string = MeetingAssistantTools.requireTextArg(args, 'meeting_id', 64, false);
      const optTitle: string = MeetingAssistantTools.optionalTextArg(args, 'title', 128);
      let resolvedTitle: string = optTitle;
      if (resolvedTitle.length === 0) {
        const list: Array<ScheduledMeetingItem> = executor.getScheduledMeetings();
        for (let i: number = 0; i < list.length; i++) {
          if (list[i].meetingId === meetingId || list[i].meetingNumber === meetingId) {
            resolvedTitle = list[i].title.trim();
            break;
          }
        }
      }
      norm['meeting_id'] = meetingId;
      const safeTitle: string = SafeLogRedactor.redactText(resolvedTitle);
      preview = safeTitle.length > 0
        ? (isEn ? `Cancel scheduled meeting "${safeTitle}" (${meetingId})` : `取消预约会议「${safeTitle}」(${meetingId})`)
        : (isEn ? `Cancel scheduled meeting ${meetingId}` : `取消预约会议 ${meetingId}`);
    } else if (toolId === 'manage_contact_group') {
      return MeetingAssistantTools.prepareManageContactGroup(args, toolCallId, executor);
    } else if (toolId === 'update_contact_relation') {
      return MeetingAssistantTools.prepareUpdateContactRelation(args, toolCallId, executor);
    } else if (toolId === 'manage_contact_request') {
      return MeetingAssistantTools.prepareManageContactRequest(args, toolCallId, executor);
    } else if (toolId === 'update_my_profile') {
      return MeetingAssistantTools.prepareUpdateMyProfile(args, toolCallId, executor);
    } else if (toolId === 'call_contact') {
      MeetingAssistantTools.assertOnlyKeys(args, ['target_user_id', 'media_type']);
      const targetId: string = MeetingAssistantTools.requireTextArg(args, 'target_user_id', 128, false);
      const selfProfile: UserProfile | null = executor.getProfile();
      if (selfProfile !== null && selfProfile.userId === targetId) {
        throw new AssistantPolicyError(isEn ? 'Cannot call yourself.' : '不能向自己发起通话。');
      }
      const contacts: Array<ContactUser> = executor.getContacts();
      for (let i: number = 0; i < contacts.length; i++) {
        if (contacts[i].userId === targetId && contacts[i].isBlocked === true) {
          throw new AssistantPolicyError(AppStrings.get('tool_err_call_blocked_contact'));
        }
      }
      const mediaType: string = MeetingAssistantTools.optionalTextArg(args, 'media_type', 16, 'video').toLowerCase();
      if (mediaType !== 'audio' && mediaType !== 'video') {
        throw new AssistantPolicyError(isEn ? 'media_type must be audio or video.' : 'media_type 仅支持 audio 或 video。');
      }
      const displayName: string = MeetingAssistantTools.resolveTargetDisplayName(executor, targetId);
      const safeName: string = SafeLogRedactor.redactText(displayName);
      norm['target_user_id'] = targetId;
      norm['media_type'] = mediaType;
      norm['mode'] = inMeeting ? 'meeting_invite' : 'direct_call';
      norm['display_name'] = safeName;
      if (inMeeting) {
        preview = isEn ? `Invite ${safeName} into the active meeting` : `邀请 ${safeName} 加入当前会议`;
      } else if (mediaType === 'audio') {
        preview = isEn ? `Start audio call with ${safeName}` : `向 ${safeName} 发起语音通话`;
      } else {
        preview = isEn ? `Start video call with ${safeName}` : `向 ${safeName} 发起视频通话`;
      }
    } else {
      throw new AssistantPolicyError(`Unsupported write tool: ${toolId}`);
    }

    return {
      id: util.generateRandomUUID(true),
      toolId: toolId,
      preview: preview,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static assertOnlyKeys(args: Record<string, Object>, allowed: Array<string>): void {
    const keys: Array<string> = Object.keys(args);
    for (let i: number = 0; i < keys.length; i++) {
      if (allowed.indexOf(keys[i]) < 0) {
        throw new AssistantPolicyError(`Unsupported parameter: ${keys[i]}`);
      }
    }
  }

  private static hasArg(args: Record<string, Object>, key: string): boolean {
    const v: Object | undefined = args[key];
    return v !== undefined && v !== null;
  }

  private static requireBoolArg(args: Record<string, Object>, key: string): boolean {
    const v: Object | undefined = args[key];
    if (typeof v !== 'boolean') {
      throw new AssistantPolicyError(`Parameter "${key}" must be a boolean.`);
    }
    return v as boolean;
  }

  private static optionalBoolArg(
    args: Record<string, Object>,
    key: string,
    defaultVal: boolean
  ): boolean {
    if (!MeetingAssistantTools.hasArg(args, key)) {
      return defaultVal;
    }
    return MeetingAssistantTools.requireBoolArg(args, key);
  }

  private static parseExactIntValue(rawVal: Object | undefined): number | null {
    if (typeof rawVal !== 'number' || !Number.isFinite(rawVal) || !Number.isInteger(rawVal)) {
      return null;
    }
    if (rawVal < -2147483648 || rawVal > 2147483647) {
      return null;
    }
    return rawVal;
  }

  private static requireExactIntArg(args: Record<string, Object>, key: string): number {
    const n: number | null = MeetingAssistantTools.parseExactIntValue(args[key]);
    if (n === null) {
      throw new AssistantPolicyError(`Parameter "${key}" must be an integer.`);
    }
    return n;
  }

  private static optionalBoundedInt(
    args: Record<string, Object>,
    key: string,
    defaultVal: number,
    minVal: number,
    maxVal: number
  ): number {
    if (!MeetingAssistantTools.hasArg(args, key)) {
      return defaultVal;
    }
    const n: number = MeetingAssistantTools.requireExactIntArg(args, key);
    return Math.min(Math.max(n, minVal), maxVal);
  }

  private static hasInvalidControlChars(text: string, allowNewline: boolean): boolean {
    for (let i: number = 0; i < text.length; i++) {
      const code: number = text.charCodeAt(i);
      if (code === 0x7f) {
        return true;
      }
      if (code < 0x20) {
        if (allowNewline && code === 0x0a) {
          continue;
        }
        return true;
      }
    }
    return false;
  }

  private static requireTextArg(
    args: Record<string, Object>,
    key: string,
    maxLen: number,
    allowNewline: boolean
  ): string {
    const v: Object | undefined = args[key];
    if (typeof v !== 'string') {
      throw new AssistantPolicyError(`Parameter "${key}" must be a non-empty string.`);
    }
    const trimmed: string = (v as string).trim();
    const hardCap: number = Math.min(maxLen, MAX_STRING_FIELD_LEN);
    if (trimmed.length === 0 || trimmed.length > hardCap || MeetingAssistantTools.hasInvalidControlChars(trimmed, allowNewline)) {
      throw new AssistantPolicyError(`Parameter "${key}" is invalid or exceeds ${hardCap} characters.`);
    }
    return trimmed;
  }

  private static optionalTextArg(
    args: Record<string, Object>,
    key: string,
    maxLen: number,
    defaultVal: string = ''
  ): string {
    if (!MeetingAssistantTools.hasArg(args, key)) {
      return defaultVal;
    }
    const v: Object | undefined = args[key];
    if (typeof v !== 'string') {
      throw new AssistantPolicyError(`Parameter "${key}" must be a string.`);
    }
    const trimmed: string = (v as string).trim();
    const hardCap: number = Math.min(maxLen, MAX_STRING_FIELD_LEN);
    if (trimmed.length > hardCap || MeetingAssistantTools.hasInvalidControlChars(trimmed, false)) {
      throw new AssistantPolicyError(`Parameter "${key}" exceeds ${hardCap} characters or contains control characters.`);
    }
    return trimmed;
  }

  private static requireStringArrayArg(
    args: Record<string, Object>,
    key: string,
    maxItems: number,
    maxItemLen: number
  ): Array<string> {
    const v: Object | undefined = args[key];
    if (!Array.isArray(v)) {
      throw new AssistantPolicyError(`Parameter "${key}" must be an array.`);
    }
    const arr: Array<Object> = v as Array<Object>;
    if (arr.length > maxItems) {
      throw new AssistantPolicyError(`Parameter "${key}" exceeds ${maxItems} items.`);
    }
    const out: Array<string> = [];
    const hardCap: number = Math.min(maxItemLen, MAX_STRING_FIELD_LEN);
    for (let i: number = 0; i < arr.length; i++) {
      if (typeof arr[i] !== 'string') {
        throw new AssistantPolicyError(`Elements of "${key}" must be strings.`);
      }
      const item: string = (arr[i] as string).trim();
      if (item.length === 0) {
        continue;
      }
      if (item.length > hardCap || MeetingAssistantTools.hasInvalidControlChars(item, false)) {
        throw new AssistantPolicyError(`Element in "${key}" is invalid.`);
      }
      out.push(item);
    }
    return out;
  }

  private static yesNoLabel(val: boolean): string {
    if (AppStrings.currentLanguageCode() === 'en') {
      return val ? 'Yes' : 'No';
    }
    return val ? '是' : '否';
  }

  private static onOffLabel(val: boolean): string {
    if (AppStrings.currentLanguageCode() === 'en') {
      return val ? 'On' : 'Off';
    }
    return val ? '开启' : '关闭';
  }

  private static formatPrefDiff(label: string, oldVal: string, newVal: string): string {
    return AppStrings.format('tool_preview_pref_diff_item', label, oldVal, newVal);
  }

  private static formatMediaDevicesResult(
    summary: AssistantMediaDeviceSummary,
    settings: UserSettings
  ): Record<string, Object> {
    const camerasOut: Array<Record<string, Object>> = [];
    const rawCameras: Array<AssistantMediaDeviceEntry> = summary.cameras ?? [];
    if (rawCameras.length > 0) {
      for (let i: number = 0; i < rawCameras.length; i++) {
        const c: AssistantMediaDeviceEntry = rawCameras[i];
        const row: Record<string, Object> = {};
        row['id'] = SafeLogRedactor.redactText(c.id);
        row['name'] = SafeLogRedactor.redactText(c.name);
        row['isDefault'] = c.isDefault;
        if (c.kind !== undefined && c.kind.trim().length > 0) {
          row['facing'] = SafeLogRedactor.redactText(c.kind.trim());
        }
        camerasOut.push(row);
      }
    } else {
      const frontRow: Record<string, Object> = {};
      frontRow['id'] = 'front';
      frontRow['name'] = AppStrings.currentLanguageCode() === 'en' ? 'Front Camera' : '前置摄像头';
      frontRow['isDefault'] = summary.cameraFacing === 'front';
      frontRow['facing'] = 'front';
      camerasOut.push(frontRow);
      const backRow: Record<string, Object> = {};
      backRow['id'] = 'back';
      backRow['name'] = AppStrings.currentLanguageCode() === 'en' ? 'Back Camera' : '后置摄像头';
      backRow['isDefault'] = summary.cameraFacing !== 'front';
      backRow['facing'] = 'back';
      camerasOut.push(backRow);
    }

    const micsOut: Array<Record<string, Object>> = [];
    const rawMics: Array<AssistantMediaDeviceEntry> = summary.microphones ?? [];
    if (rawMics.length > 0) {
      for (let i: number = 0; i < rawMics.length; i++) {
        const m: AssistantMediaDeviceEntry = rawMics[i];
        const row: Record<string, Object> = {};
        row['id'] = SafeLogRedactor.redactText(m.id);
        row['name'] = SafeLogRedactor.redactText(m.name);
        row['isDefault'] = m.isDefault;
        if (m.kind !== undefined && m.kind.trim().length > 0) {
          row['type'] = SafeLogRedactor.redactText(m.kind.trim());
        }
        micsOut.push(row);
      }
    } else {
      const micRow: Record<string, Object> = {};
      micRow['id'] = 'default_mic';
      micRow['name'] = AppStrings.currentLanguageCode() === 'en' ? 'System Microphone' : '系统麦克风';
      micRow['isDefault'] = true;
      micRow['type'] = 'built_in';
      micsOut.push(micRow);
    }

    const speakersOut: Array<Record<string, Object>> = [];
    const rawSpeakers: Array<AssistantMediaDeviceEntry> = summary.speakers ?? [];
    if (rawSpeakers.length > 0) {
      for (let i: number = 0; i < rawSpeakers.length; i++) {
        const spk: AssistantMediaDeviceEntry = rawSpeakers[i];
        const row: Record<string, Object> = {};
        row['id'] = SafeLogRedactor.redactText(spk.id);
        row['name'] = SafeLogRedactor.redactText(spk.name);
        row['isDefault'] = spk.isDefault;
        if (spk.kind !== undefined && spk.kind.trim().length > 0) {
          row['type'] = SafeLogRedactor.redactText(spk.kind.trim());
        }
        speakersOut.push(row);
      }
    } else {
      for (let i: number = 0; i < summary.availableRoutes.length; i++) {
        const route: string = summary.availableRoutes[i];
        const row: Record<string, Object> = {};
        row['id'] = SafeLogRedactor.redactText(route);
        row['name'] = SafeLogRedactor.redactText(route);
        row['isDefault'] = route === summary.audioRoute;
        row['type'] = SafeLogRedactor.redactText(route);
        speakersOut.push(row);
      }
    }

    const out: Record<string, Object> = {};
    out['cameras'] = camerasOut;
    out['microphones'] = micsOut;
    out['speakers'] = speakersOut;
    out['selectedCameraDeviceId'] = SafeLogRedactor.redactText(
      summary.selectedCameraDeviceId !== undefined && summary.selectedCameraDeviceId.trim().length > 0
        ? summary.selectedCameraDeviceId
        : (summary.cameraFacing === 'front' ? 'front' : 'back')
    );
    out['selectedMicrophoneDeviceId'] = SafeLogRedactor.redactText(
      summary.selectedMicrophoneDeviceId !== undefined && summary.selectedMicrophoneDeviceId.trim().length > 0
        ? summary.selectedMicrophoneDeviceId
        : 'default_mic'
    );
    out['selectedSpeakerDeviceId'] = SafeLogRedactor.redactText(
      summary.selectedSpeakerDeviceId !== undefined && summary.selectedSpeakerDeviceId.trim().length > 0
        ? summary.selectedSpeakerDeviceId
        : summary.audioRoute
    );
    out['preferFrontCamera'] = summary.preferFrontCamera !== undefined
      ? summary.preferFrontCamera
      : settings.preferFrontCamera;
    out['audioRoute'] = SafeLogRedactor.redactText(summary.audioRoute);
    out['activeAudioRoute'] = SafeLogRedactor.redactText(
      summary.activeAudioRoute !== undefined && summary.activeAudioRoute.trim().length > 0
        ? summary.activeAudioRoute
        : summary.audioRoute
    );
    out['cameraFacing'] = SafeLogRedactor.redactText(summary.cameraFacing);
    out['availableRoutes'] = summary.availableRoutes;
    out['micEnabled'] = summary.micEnabled;
    out['cameraEnabled'] = summary.cameraEnabled;
    return out;
  }

  private static formatContactGroupsResult(
    executor: AssistantHostExecutor,
    includeMembers: boolean
  ): Record<string, Object> {
    const groups: Array<GroupInfo> = executor.getGroups();
    const contacts: Array<ContactUser> = includeMembers ? executor.getContacts() : [];
    const groupsOut: Array<Record<string, Object>> = [];
    const limit: number = Math.min(groups.length, 20);
    for (let i: number = 0; i < limit; i++) {
      const g: GroupInfo = groups[i];
      const row: Record<string, Object> = {};
      row['groupId'] = g.groupId;
      row['name'] = SafeLogRedactor.redactText(g.groupName);
      row['groupName'] = SafeLogRedactor.redactText(g.groupName);
      row['memberCount'] = g.memberCount;
      if (includeMembers) {
        const members: Array<Record<string, Object>> = [];
        for (let cIdx: number = 0; cIdx < contacts.length && members.length < 15; cIdx++) {
          const c: ContactUser = contacts[cIdx];
          const gIds: Array<string> = c.groupIds ?? [];
          if (gIds.indexOf(g.groupId) >= 0) {
            const mRow: Record<string, Object> = {};
            mRow['userId'] = c.userId;
            const dName: string = c.remark.trim().length > 0 ? c.remark.trim() : c.nickname.trim();
            mRow['name'] = SafeLogRedactor.redactText(dName.length > 0 ? dName : c.userId);
            members.push(mRow);
          }
        }
        row['members'] = members;
      }
      groupsOut.push(row);
    }
    const out: Record<string, Object> = {};
    out['groups'] = groupsOut;
    return out;
  }

  private static flattenDepartments(
    depts: Array<OrgDepartment>,
    out: Array<OrgDepartment>
  ): void {
    for (let i: number = 0; i < depts.length; i++) {
      const d: OrgDepartment = depts[i];
      out.push(d);
      if (d.childDepartments.length > 0) {
        MeetingAssistantTools.flattenDepartments(d.childDepartments, out);
      }
    }
  }

  private static formatOrgDepartmentsResult(
    executor: AssistantHostExecutor,
    deptId: string,
    deptName: string
  ): Record<string, Object> {
    const restrictedList: Array<string> = executor.getRestrictedDeptIds?.() ?? [];
    const restrictedSet: Set<string> = new Set<string>(restrictedList);
    const treeDepts: Array<OrgDepartment> = executor.getDepartments();
    const flatDepts: Array<OrgDepartment> = [];
    MeetingAssistantTools.flattenDepartments(treeDepts, flatDepts);

    let selected: OrgDepartment | null = null;
    if (deptId.length > 0) {
      for (let i: number = 0; i < flatDepts.length; i++) {
        if (flatDepts[i].departmentId === deptId) {
          selected = flatDepts[i];
          break;
        }
      }
    } else if (deptName.length > 0) {
      const lowerName: string = deptName.toLowerCase();
      for (let i: number = 0; i < flatDepts.length; i++) {
        if (flatDepts[i].name.trim().toLowerCase() === lowerName) {
          selected = flatDepts[i];
          break;
        }
      }
    }

    const deptsOut: Array<Record<string, Object>> = [];
    const cap: number = Math.min(flatDepts.length, MAX_PARTICIPANTS_PAGE);
    for (let i: number = 0; i < cap; i++) {
      const d: OrgDepartment = flatDepts[i];
      const isRestricted: boolean = restrictedSet.has(d.departmentId);
      const cachedCount: number = isRestricted
        ? 0
        : (executor.getDeptMembers(d.departmentId).length > 0
            ? executor.getDeptMembers(d.departmentId).length
            : d.members.length);
      const row: Record<string, Object> = {};
      row['deptId'] = d.departmentId;
      row['departmentId'] = d.departmentId;
      row['parentId'] = d.parentDepartmentId;
      row['name'] = SafeLogRedactor.redactText(d.name);
      row['sortOrder'] = d.order;
      row['membersRestricted'] = isRestricted;
      row['cachedMemberCount'] = cachedCount;
      deptsOut.push(row);
    }

    const out: Record<string, Object> = {};
    out['hasOrganization'] = flatDepts.length > 0;
    out['count'] = flatDepts.length;
    out['departments'] = deptsOut;

    const targetDeptId: string = selected !== null ? selected.departmentId : deptId;
    if (targetDeptId.length > 0) {
      const targetRestricted: boolean = restrictedSet.has(targetDeptId);
      out['membersRestricted'] = targetRestricted;
      const membersOut: Array<Record<string, Object>> = [];
      if (!targetRestricted) {
        const execMembers: Array<OrgMember> = executor.getDeptMembers(targetDeptId);
        const pool: Array<OrgMember> = execMembers.length > 0
          ? execMembers
          : (selected !== null ? selected.members : []);
        for (let i: number = 0; i < pool.length && i < MAX_PARTICIPANTS_PAGE; i++) {
          const m: OrgMember = pool[i];
          const mRow: Record<string, Object> = {};
          mRow['userId'] = SafeLogRedactor.redactText(m.userId);
          mRow['displayName'] = SafeLogRedactor.redactText(m.nickname);
          mRow['jobTitle'] = SafeLogRedactor.redactText(m.position);
          mRow['departmentName'] = SafeLogRedactor.redactText(m.departmentName);
          membersOut.push(mRow);
        }
      }
      out['members'] = membersOut;
    }
    return out;
  }

  private static prepareUpdatePreferences(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    MeetingAssistantTools.assertOnlyKeys(args, [
      'enable_microphone_on_join',
      'enable_camera_on_join',
      'mirror_mode',
      'camera_video_codec',
      'screen_share_resolution',
      'screen_share_fps',
      'all_meetings_e2ee',
      'quick_meetings_e2ee',
      'theme',
      'audio_route',
      'keep_screen_on',
      'prefer_front_camera',
      'share_privacy_shield',
      'copilot_auto_captions',
      'copilot_translate',
      'copilot_auto_minutes'
    ]);
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const cur: UserSettings = executor.getSettings();
    const norm: Record<string, Object> = {};
    const lines: Array<string> = [];

    const addBoolDiff = (
      argKey: string,
      normKey: string,
      zhLabel: string,
      enLabel: string,
      curVal: boolean
    ): void => {
      if (!MeetingAssistantTools.hasArg(args, argKey)) {
        return;
      }
      const nextVal: boolean = MeetingAssistantTools.requireBoolArg(args, argKey);
      norm[normKey] = nextVal;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? enLabel : zhLabel,
          MeetingAssistantTools.onOffLabel(curVal),
          MeetingAssistantTools.onOffLabel(nextVal)
        )
      );
    };

    addBoolDiff('enable_microphone_on_join', 'enable_microphone_on_join', '入会默认开启麦克风', 'Mic on join', cur.defaultMicOn);
    addBoolDiff('enable_camera_on_join', 'enable_camera_on_join', '入会默认开启摄像头', 'Camera on join', cur.defaultCameraOn);
    addBoolDiff('keep_screen_on', 'keep_screen_on', '会议中屏幕常亮', 'Keep screen on', cur.keepScreenOnInMeeting);
    addBoolDiff('prefer_front_camera', 'prefer_front_camera', '优先使用前置摄像头', 'Prefer front camera', cur.preferFrontCamera);
    addBoolDiff('copilot_auto_captions', 'copilot_auto_captions', '入会后自动开启实时字幕', 'Auto captions on join', cur.copilotAutoCaptions);
    addBoolDiff('copilot_translate', 'copilot_translate', '启用字幕实时翻译', 'Live caption translation', cur.copilotTranslateEnabled);
    addBoolDiff('copilot_auto_minutes', 'copilot_auto_minutes', '离会自动保存 AI 纪要', 'Auto-save AI minutes', cur.copilotAutoMinutes);

    if (MeetingAssistantTools.hasArg(args, 'share_privacy_shield')) {
      const shield: boolean = MeetingAssistantTools.requireBoolArg(args, 'share_privacy_shield');
      norm['share_privacy_shield'] = shield;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Screen share privacy shield' : '屏幕共享隐私遮罩',
          isEn ? 'Current' : '当前设置',
          MeetingAssistantTools.onOffLabel(shield)
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'all_meetings_e2ee')) {
      const e2ee: boolean = MeetingAssistantTools.requireBoolArg(args, 'all_meetings_e2ee');
      norm['all_meetings_e2ee'] = e2ee;
      norm['e2ee_default'] = e2ee;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Default E2EE for meetings' : '会议默认端到端加密',
          MeetingAssistantTools.onOffLabel(cur.e2eeEnabled),
          MeetingAssistantTools.onOffLabel(e2ee)
        )
      );
    } else if (MeetingAssistantTools.hasArg(args, 'quick_meetings_e2ee')) {
      const e2ee: boolean = MeetingAssistantTools.requireBoolArg(args, 'quick_meetings_e2ee');
      norm['all_meetings_e2ee'] = e2ee;
      norm['quick_meetings_e2ee'] = e2ee;
      norm['e2ee_default'] = e2ee;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Default E2EE for quick meetings' : '快速会议默认端到端加密',
          MeetingAssistantTools.onOffLabel(cur.e2eeEnabled),
          MeetingAssistantTools.onOffLabel(e2ee)
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'mirror_mode')) {
      const rawMirror: string = MeetingAssistantTools.requireTextArg(args, 'mirror_mode', 32, false).toLowerCase();
      let mirrorBool: boolean;
      if (rawMirror === 'off' || rawMirror === 'none') {
        mirrorBool = false;
      } else if (
        rawMirror === 'local_only' ||
        rawMirror === 'local' ||
        rawMirror === 'local_and_remote' ||
        rawMirror === 'all' ||
        rawMirror === 'both'
      ) {
        mirrorBool = true;
      } else {
        throw new AssistantPolicyError(isEn ? 'Invalid mirror_mode value.' : '无效的镜像模式取值。');
      }
      norm['mirror_mode'] = mirrorBool ? 'local_only' : 'off';
      norm['cam_mirror'] = mirrorBool;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Camera mirror' : '本地摄像头镜像',
          MeetingAssistantTools.onOffLabel(cur.mirrorLocalCamera),
          MeetingAssistantTools.onOffLabel(mirrorBool)
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'camera_video_codec')) {
      const rawCodec: string = MeetingAssistantTools.requireTextArg(args, 'camera_video_codec', 24, false).toLowerCase();
      if (['auto', 'h264', 'h.264', 'avc', 'h265', 'h.265', 'hevc', 'vp8', 'vp9', 'av1'].indexOf(rawCodec) < 0) {
        throw new AssistantPolicyError(isEn ? 'Unsupported video codec.' : '不支持的视频编码格式。');
      }
      norm['camera_video_codec'] = rawCodec;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Video codec' : '视频编码格式与策略',
          `${cur.videoCodecPreference} (mode=${cur.videoEncoderMode})`,
          rawCodec
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'screen_share_resolution') || MeetingAssistantTools.hasArg(args, 'screen_share_fps')) {
      const res: string = MeetingAssistantTools.optionalTextArg(args, 'screen_share_resolution', 16).toLowerCase();
      const fps: number | null = MeetingAssistantTools.hasArg(args, 'screen_share_fps')
        ? MeetingAssistantTools.requireExactIntArg(args, 'screen_share_fps')
        : null;
      let targetMode: string;
      let targetRes: string;
      let targetFps: number;
      if ((res === '1080p' && (fps === null || fps === 30)) || (res.length === 0 && fps === 30)) {
        targetMode = 'Smooth';
        targetRes = '1080p';
        targetFps = 30;
      } else if ((res === '1440p' && (fps === null || fps === 20)) || (res.length === 0 && fps === 20)) {
        targetMode = 'Clarity';
        targetRes = '1440p';
        targetFps = 20;
      } else {
        throw new AssistantPolicyError(isEn ? 'Unsupported screen share quality preset.' : '不支持的屏幕共享分辨率或帧率组合。');
      }
      norm['screen_share_resolution'] = targetRes;
      norm['screen_share_fps'] = targetFps;
      norm['share_quality_mode'] = targetMode;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Screen share quality' : '屏幕共享画质',
          isEn ? 'Current' : '当前设置',
          `${targetRes} ${targetFps}fps`
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'theme')) {
      const rawTheme: string = MeetingAssistantTools.requireTextArg(args, 'theme', 24, false).toLowerCase();
      if (['dark', 'obsidian', 'teal', 'light', 'business_light'].indexOf(rawTheme) < 0) {
        throw new AssistantPolicyError(isEn ? 'Unsupported theme.' : '不支持的主题样式。');
      }
      norm['theme'] = rawTheme;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Theme' : '界面主题',
          String(cur.appearanceMode),
          rawTheme
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'audio_route')) {
      const rawRoute: string = MeetingAssistantTools.requireTextArg(args, 'audio_route', 24, false).toLowerCase();
      if (['speaker', 'bluetooth', 'bluetooth_sco', 'earpiece', 'system', 'system_default'].indexOf(rawRoute) < 0) {
        throw new AssistantPolicyError(isEn ? 'Unsupported audio route.' : '不支持的音频输出路由。');
      }
      norm['audio_route'] = rawRoute;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Audio route' : '音频输出设备',
          executor.getMediaDeviceSummary().audioRoute,
          rawRoute
        )
      );
    }

    if (lines.length === 0) {
      throw new AssistantPolicyError(isEn ? 'At least one preference field is required.' : '请至少提供一项需要更新的偏好设置。');
    }
    const header: string = isEn ? 'Update client preferences:' : '更新客户端偏好设置：';
    return {
      id: util.generateRandomUUID(true),
      toolId: 'update_client_preferences',
      preview: `${header}\n${lines.join('\n')}`,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static prepareSetJoinMediaPreferences(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    MeetingAssistantTools.assertOnlyKeys(args, [
      'enable_microphone_on_join',
      'enable_camera_on_join',
      'cam_mirror',
      'mirror_mode',
      'prefer_front_camera'
    ]);
    const hasCamMirror: boolean = MeetingAssistantTools.hasArg(args, 'cam_mirror');
    const hasMirrorMode: boolean = MeetingAssistantTools.hasArg(args, 'mirror_mode');
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    if (hasCamMirror && hasMirrorMode) {
      throw new AssistantPolicyError(isEn ? 'Specify either cam_mirror or mirror_mode, not both.' : 'cam_mirror 与 mirror_mode 不能同时传入。');
    }

    const cur: UserSettings = executor.getSettings();
    const norm: Record<string, Object> = {};
    const lines: Array<string> = [];

    if (MeetingAssistantTools.hasArg(args, 'enable_microphone_on_join')) {
      const v: boolean = MeetingAssistantTools.requireBoolArg(args, 'enable_microphone_on_join');
      norm['enable_microphone_on_join'] = v;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Mic on join' : '入会默认开启麦克风',
          MeetingAssistantTools.onOffLabel(cur.defaultMicOn),
          MeetingAssistantTools.onOffLabel(v)
        )
      );
    }
    if (MeetingAssistantTools.hasArg(args, 'enable_camera_on_join')) {
      const v: boolean = MeetingAssistantTools.requireBoolArg(args, 'enable_camera_on_join');
      norm['enable_camera_on_join'] = v;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Camera on join' : '入会默认开启摄像头',
          MeetingAssistantTools.onOffLabel(cur.defaultCameraOn),
          MeetingAssistantTools.onOffLabel(v)
        )
      );
    }
    if (hasCamMirror) {
      const v: boolean = MeetingAssistantTools.requireBoolArg(args, 'cam_mirror');
      norm['cam_mirror'] = v;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Camera mirror' : '本地摄像头镜像',
          MeetingAssistantTools.onOffLabel(cur.mirrorLocalCamera),
          MeetingAssistantTools.onOffLabel(v)
        )
      );
    }
    if (hasMirrorMode) {
      const raw: string = MeetingAssistantTools.requireTextArg(args, 'mirror_mode', 32, false).toLowerCase();
      let mirror: boolean;
      if (raw === 'off' || raw === 'none') {
        mirror = false;
      } else if (raw === 'local_only' || raw === 'local' || raw === 'local_and_remote' || raw === 'all' || raw === 'both') {
        mirror = true;
      } else {
        throw new AssistantPolicyError(isEn ? 'Invalid mirror_mode value.' : '无效的镜像模式取值。');
      }
      norm['cam_mirror'] = mirror;
      norm['mirror_mode'] = mirror ? 'local_only' : 'off';
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Camera mirror' : '本地摄像头镜像',
          MeetingAssistantTools.onOffLabel(cur.mirrorLocalCamera),
          MeetingAssistantTools.onOffLabel(mirror)
        )
      );
    }
    if (MeetingAssistantTools.hasArg(args, 'prefer_front_camera')) {
      const v: boolean = MeetingAssistantTools.requireBoolArg(args, 'prefer_front_camera');
      norm['prefer_front_camera'] = v;
      lines.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Prefer front camera' : '优先使用前置摄像头',
          MeetingAssistantTools.onOffLabel(cur.preferFrontCamera),
          MeetingAssistantTools.onOffLabel(v)
        )
      );
    }

    if (lines.length === 0) {
      throw new AssistantPolicyError(isEn ? 'At least one join preference is required.' : '请至少提供一项入会媒体偏好。');
    }
    const header: string = isEn ? 'Update join media preferences:' : '更新入会音视频偏好：';
    return {
      id: util.generateRandomUUID(true),
      toolId: 'set_join_media_preferences',
      preview: `${header}\n${lines.join('\n')}`,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static prepareJoinOrStartMeeting(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    if (executor.isInMeeting() || executor.getMeetingState().connected) {
      throw new AssistantPolicyError(isEn ? 'You are already in an active meeting.' : '当前已在会议中，无法再次入会或发起快速会议。');
    }
    MeetingAssistantTools.assertOnlyKeys(args, [
      'mode',
      'meeting_id',
      'password',
      'display_name',
      'title',
      'duration_minutes',
      'enable_microphone_on_join',
      'enable_camera_on_join'
    ]);
    const mode: string = MeetingAssistantTools.requireTextArg(args, 'mode', 24, false).toLowerCase();
    const norm: Record<string, Object> = {};
    norm['mode'] = mode;
    const lines: Array<string> = [];

    const displayName: string = MeetingAssistantTools.optionalTextArg(args, 'display_name', 64);
    if (displayName.length > 0) {
      norm['display_name'] = displayName;
    }
    if (MeetingAssistantTools.hasArg(args, 'enable_microphone_on_join')) {
      const mic: boolean = MeetingAssistantTools.requireBoolArg(args, 'enable_microphone_on_join');
      norm['enable_microphone_on_join'] = mic;
      lines.push(
        (isEn ? 'Microphone: ' : '麦克风：') +
        (mic ? (isEn ? 'On' : '开启') : (isEn ? 'Muted' : '静音'))
      );
    }
    if (MeetingAssistantTools.hasArg(args, 'enable_camera_on_join')) {
      const cam: boolean = MeetingAssistantTools.requireBoolArg(args, 'enable_camera_on_join');
      norm['enable_camera_on_join'] = cam;
      lines.push(
        (isEn ? 'Camera: ' : '摄像头：') +
        MeetingAssistantTools.onOffLabel(cam)
      );
    }

    if (mode === 'join') {
      if (MeetingAssistantTools.hasArg(args, 'duration_minutes')) {
        throw new AssistantPolicyError(isEn ? 'duration_minutes is not valid for join mode.' : '加入已有会议时不支持传入 duration_minutes。');
      }
      const rawMeetingId: string = MeetingAssistantTools.requireTextArg(args, 'meeting_id', 64, false);
      const cleanMeetingId: string = rawMeetingId.split('-').join('').split(' ').join('');
      if (cleanMeetingId.length === 0) {
        throw new AssistantPolicyError(isEn ? 'meeting_id is required.' : '请提供有效的会议号。');
      }
      norm['meeting_id'] = cleanMeetingId;
      const previewLines: Array<string> = [
        isEn ? `Join meeting: ${SafeLogRedactor.redactText(cleanMeetingId)}` : `加入会议：${SafeLogRedactor.redactText(cleanMeetingId)}`
      ];
      const title: string = MeetingAssistantTools.optionalTextArg(args, 'title', 128);
      if (title.length > 0) {
        norm['title'] = title;
        previewLines.push((isEn ? 'Title: ' : '会议主题：') + SafeLogRedactor.redactText(title));
      }
      const pwd: string = MeetingAssistantTools.optionalTextArg(args, 'password', 64);
      if (pwd.length > 0) {
        norm['password'] = pwd;
        previewLines.push(isEn ? 'Password: (provided)' : '入会密码：（已提供）');
      }
      for (let i: number = 0; i < lines.length; i++) {
        previewLines.push(lines[i]);
      }
      return {
        id: util.generateRandomUUID(true),
        toolId: 'join_or_start_meeting',
        preview: previewLines.join('\n'),
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    if (mode === 'quick_meeting') {
      if (MeetingAssistantTools.hasArg(args, 'meeting_id') || MeetingAssistantTools.hasArg(args, 'password')) {
        throw new AssistantPolicyError(isEn ? 'quick_meeting does not accept meeting_id or password.' : '发起快速会议时不支持传入 meeting_id 或 password。');
      }
      const rawTitle: string = MeetingAssistantTools.optionalTextArg(args, 'title', 128);
      const effectiveTitle: string = rawTitle.length > 0
        ? rawTitle
        : MeetingAssistantTools.defaultMeetingTitle(executor, true);
      const mins: number = MeetingAssistantTools.hasArg(args, 'duration_minutes')
        ? MeetingAssistantTools.requireExactIntArg(args, 'duration_minutes')
        : 60;
      if (mins < 15 || mins > 480) {
        throw new AssistantPolicyError(isEn ? 'duration_minutes must be between 15 and 480.' : '快速会议时长需在 15~480 分钟之间。');
      }
      norm['title'] = effectiveTitle;
      norm['duration_minutes'] = mins;
      const previewLines: Array<string> = [
        isEn ? 'Start instant quick meeting:' : '立即发起快速会议：',
        (isEn ? 'Title: ' : '主题：') + SafeLogRedactor.redactText(effectiveTitle),
        isEn ? `Duration: ${mins} min` : `时长：${mins} 分钟`
      ];
      for (let i: number = 0; i < lines.length; i++) {
        previewLines.push(lines[i]);
      }
      return {
        id: util.generateRandomUUID(true),
        toolId: 'join_or_start_meeting',
        preview: previewLines.join('\n'),
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    throw new AssistantPolicyError(isEn ? 'Unsupported join_or_start_meeting mode.' : '不支持的 join_or_start_meeting 模式。');
  }

  private static prepareScheduleMeeting(
    toolId: string,
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor,
    isUpdate: boolean
  ): PreparedAssistantAction {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const allowed: Array<string> = [
      'title',
      'start_time',
      'duration_minutes',
      'time_zone',
      'password',
      'repeat_type',
      'repeat_unit',
      'repeat_interval',
      'repeat_days_of_week',
      'repeat_end_time',
      'repeat_times',
      'disable_camera_on_join',
      'disable_microphone_on_join',
      'allow_early_join',
      'invitee_user_ids'
    ];
    if (isUpdate) {
      allowed.push('meeting_id');
    }
    MeetingAssistantTools.assertOnlyKeys(args, allowed);

    const norm: Record<string, Object> = {};
    const lines: Array<string> = [];

    if (isUpdate) {
      const meetingId: string = MeetingAssistantTools.requireTextArg(args, 'meeting_id', 64, false);
      norm['meeting_id'] = meetingId;
    }

    const rawTz: string = MeetingAssistantTools.optionalTextArg(args, 'time_zone', 64);
    const canonicalTz: string = MeetingAssistantTools.resolveTimeZoneId(rawTz);
    if (!isUpdate || rawTz.length > 0) {
      norm['time_zone'] = canonicalTz;
    }

    const hasTitle: boolean = MeetingAssistantTools.hasArg(args, 'title');
    if (isUpdate) {
      if (hasTitle) {
        const title: string = MeetingAssistantTools.requireTextArg(args, 'title', 128, false);
        norm['title'] = title;
        lines.push((isEn ? 'Title: ' : '主题：') + SafeLogRedactor.redactText(title));
      }
    } else {
      const rawTitle: string = MeetingAssistantTools.optionalTextArg(args, 'title', 128);
      const effectiveTitle: string = rawTitle.length > 0
        ? rawTitle
        : MeetingAssistantTools.defaultMeetingTitle(executor, false);
      norm['title'] = effectiveTitle;
      lines.push((isEn ? 'Title: ' : '主题：') + SafeLogRedactor.redactText(effectiveTitle));
    }

    let startSec: number = 0;
    const hasStart: boolean = MeetingAssistantTools.hasArg(args, 'start_time');
    if (!isUpdate || hasStart) {
      if (!hasStart) {
        throw new AssistantPolicyError(isEn ? 'start_time is required.' : '请提供有效的会议开始时间 start_time。');
      }
      const rawStartVal: Object | undefined = args['start_time'];
      if (rawStartVal === undefined || rawStartVal === null) {
        throw new AssistantPolicyError(isEn ? 'start_time is required.' : '请提供有效的会议开始时间 start_time。');
      }
      startSec = MeetingAssistantTools.parseFlexibleTimestamp(rawStartVal, canonicalTz, 0);
      norm['scheduled_time_seconds'] = startSec;
      norm['start_time'] = new Date(startSec * 1000).toISOString();
      const displayTime: string = MeetingAssistantTools.formatLocalTimestamp(startSec, canonicalTz);
      lines.push(isEn ? `Start: ${displayTime} (${canonicalTz})` : `开始时间：${displayTime}（${canonicalTz}）`);
    }

    const hasDuration: boolean = MeetingAssistantTools.hasArg(args, 'duration_minutes');
    if (!isUpdate || hasDuration) {
      const mins: number = hasDuration ? MeetingAssistantTools.requireExactIntArg(args, 'duration_minutes') : 60;
      if (mins < 1 || mins > 10080) {
        throw new AssistantPolicyError(isEn ? 'duration_minutes must be between 1 and 10080.' : '会议时长必须在 1~10080 分钟之间。');
      }
      norm['duration_minutes'] = mins;
      lines.push(isEn ? `Duration: ${mins} min` : `时长：${mins} 分钟`);
    }

    if (MeetingAssistantTools.hasArg(args, 'password')) {
      const pwd: string = MeetingAssistantTools.optionalTextArg(args, 'password', 64);
      norm['password'] = pwd;
      lines.push(
        pwd.length === 0
          ? (isEn ? 'Password: Cleared' : '密码：已清除')
          : (isEn ? 'Password: Set' : '密码：已设置')
      );
    }

    const addScheduleBool = (key: string, zhLabel: string, enLabel: string): void => {
      if (!MeetingAssistantTools.hasArg(args, key)) {
        return;
      }
      const v: boolean = MeetingAssistantTools.requireBoolArg(args, key);
      norm[key] = v;
      lines.push(`${isEn ? enLabel : zhLabel}: ${MeetingAssistantTools.onOffLabel(v)}`);
    };
    addScheduleBool('disable_camera_on_join', '入会时关闭摄像头', 'Disable camera on join');
    addScheduleBool('disable_microphone_on_join', '入会时静音', 'Disable microphone on join');
    addScheduleBool('allow_early_join', '允许提前入会', 'Allow early join');

    if (MeetingAssistantTools.hasArg(args, 'invitee_user_ids')) {
      const rawInvitees: Array<string> = MeetingAssistantTools.requireStringArrayArg(args, 'invitee_user_ids', 100, 128);
      const seen: Set<string> = new Set<string>();
      const dedupIds: Array<string> = [];
      const names: Array<string> = [];
      for (let i: number = 0; i < rawInvitees.length; i++) {
        const uid: string = rawInvitees[i];
        if (!seen.has(uid)) {
          seen.add(uid);
          dedupIds.push(uid);
          names.push(SafeLogRedactor.redactText(MeetingAssistantTools.resolveTargetDisplayName(executor, uid)));
        }
      }
      norm['invitee_user_ids'] = dedupIds;
      lines.push(
        names.length === 0
          ? (isEn ? 'Invitees: Cleared' : '受邀人：已清空')
          : `${isEn ? 'Invitees' : '受邀人'}：${names.join(isEn ? ', ' : '、')}`
      );
    }

    const repeatKeys: Array<string> = [
      'repeat_type',
      'repeat_unit',
      'repeat_interval',
      'repeat_days_of_week',
      'repeat_end_time',
      'repeat_times'
    ];
    let repeatProvided: boolean = false;
    for (let i: number = 0; i < repeatKeys.length; i++) {
      if (MeetingAssistantTools.hasArg(args, repeatKeys[i])) {
        repeatProvided = true;
        break;
      }
    }
    if (repeatProvided) {
      const repeatSpec: RepeatRuleSpec = MeetingAssistantTools.parseRepeatRule(args, startSec, canonicalTz);
      norm['repeat_type'] = repeatSpec.type;
      norm['repeat_unit'] = repeatSpec.unit;
      norm['repeat_interval'] = repeatSpec.interval;
      norm['repeat_end_seconds'] = repeatSpec.endSeconds;
      norm['repeat_times'] = repeatSpec.times;
      norm['repeat_days_of_week'] = repeatSpec.days;
      lines.push((isEn ? 'Repeat: ' : '重复周期：') + repeatSpec.summary);
    } else if (!isUpdate) {
      norm['repeat_type'] = 'None';
    }

    if (lines.length === 0) {
      throw new AssistantPolicyError(isEn ? 'At least one meeting field is required.' : '请至少提供一项会议信息修改。');
    }
    const header: string = isUpdate
      ? (isEn ? `Update scheduled meeting ${String(norm['meeting_id'])}:` : `更新预约会议 ${String(norm['meeting_id'])}：`)
      : (isEn ? 'Schedule new meeting:' : '预约新会议：');
    return {
      id: util.generateRandomUUID(true),
      toolId: toolId,
      preview: `${header}\n${lines.join('\n')}`,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static prepareManageContactGroup(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    MeetingAssistantTools.assertOnlyKeys(args, ['action', 'name', 'group_id', 'current_name', 'sort_order']);
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const act: string = MeetingAssistantTools.requireTextArg(args, 'action', 16, false).toLowerCase();
    const norm: Record<string, Object> = {};
    norm['action'] = act;
    const groups: Array<GroupInfo> = executor.getGroups();

    if (act === 'create') {
      const name: string = MeetingAssistantTools.requireTextArg(args, 'name', 32, false);
      const nameLower: string = name.toLowerCase();
      for (let i: number = 0; i < groups.length; i++) {
        if (groups[i].groupName.trim().toLowerCase() === nameLower) {
          throw new AssistantPolicyError(isEn ? 'Contact group already exists.' : '联系人分组已存在。');
        }
      }
      norm['name'] = name;
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_group',
        preview: isEn ? `Create contact group "${SafeLogRedactor.redactText(name)}"` : `创建联系人分组「${SafeLogRedactor.redactText(name)}」`,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    if (act === 'rename') {
      const newName: string = MeetingAssistantTools.requireTextArg(args, 'name', 32, false);
      const groupId: string = MeetingAssistantTools.optionalTextArg(args, 'group_id', 64);
      const curName: string = MeetingAssistantTools.optionalTextArg(args, 'current_name', 32);
      const grp: GroupInfo = MeetingAssistantTools.findGroup(groups, groupId, curName);
      if (grp.groupName.trim() === newName) {
        throw new AssistantPolicyError(isEn ? 'New group name matches current name.' : '新分组名称与当前名称相同。');
      }
      const newLower: string = newName.toLowerCase();
      for (let i: number = 0; i < groups.length; i++) {
        if (groups[i].groupId !== grp.groupId && groups[i].groupName.trim().toLowerCase() === newLower) {
          throw new AssistantPolicyError(isEn ? 'Another group already uses that name.' : '已有同名联系人分组。');
        }
      }
      norm['group_id'] = grp.groupId;
      norm['name'] = newName;
      norm['old_name'] = grp.groupName;
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_group',
        preview: isEn
          ? `Rename contact group "${SafeLogRedactor.redactText(grp.groupName)}" to "${SafeLogRedactor.redactText(newName)}"`
          : `将联系人分组「${SafeLogRedactor.redactText(grp.groupName)}」重命名为「${SafeLogRedactor.redactText(newName)}」`,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    if (act === 'reorder') {
      const groupId: string = MeetingAssistantTools.optionalTextArg(args, 'group_id', 64);
      const curName: string = MeetingAssistantTools.optionalTextArg(args, 'current_name', 32);
      const fallbackName: string = curName.length > 0 ? curName : MeetingAssistantTools.optionalTextArg(args, 'name', 32);
      const grp: GroupInfo = MeetingAssistantTools.findGroup(groups, groupId, fallbackName);
      const order: number = MeetingAssistantTools.requireExactIntArg(args, 'sort_order');
      if (order < 0) {
        throw new AssistantPolicyError(isEn ? 'sort_order must be >= 0.' : 'sort_order 不能为负数。');
      }
      norm['group_id'] = grp.groupId;
      norm['name'] = grp.groupName;
      norm['sort_order'] = order;
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_group',
        preview: isEn
          ? `Reorder contact group "${SafeLogRedactor.redactText(grp.groupName)}" to position ${order}`
          : `调整联系人分组「${SafeLogRedactor.redactText(grp.groupName)}」排序为 ${order}`,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    if (act === 'delete') {
      const groupId: string = MeetingAssistantTools.optionalTextArg(args, 'group_id', 64);
      const curName: string = MeetingAssistantTools.optionalTextArg(args, 'current_name', 32);
      const fallbackName: string = curName.length > 0 ? curName : MeetingAssistantTools.optionalTextArg(args, 'name', 32);
      const grp: GroupInfo = MeetingAssistantTools.findGroup(groups, groupId, fallbackName);
      norm['group_id'] = grp.groupId;
      norm['name'] = grp.groupName;
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_group',
        preview: isEn
          ? `Delete contact group "${SafeLogRedactor.redactText(grp.groupName)}"`
          : `删除联系人分组「${SafeLogRedactor.redactText(grp.groupName)}」`,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    throw new AssistantPolicyError(isEn ? 'Unsupported group action.' : '不支持的分组操作。');
  }

  private static prepareUpdateContactRelation(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    MeetingAssistantTools.assertOnlyKeys(args, [
      'target_user_id',
      'action',
      'is_favorite',
      'remark',
      'is_blocked',
      'group_ids',
      'group_names',
      'add_group_ids',
      'add_group_names',
      'remove_group_ids',
      'remove_group_names'
    ]);
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const targetId: string = MeetingAssistantTools.requireTextArg(args, 'target_user_id', 128, false);
    const selfId: string = executor.getProfile()?.userId.trim() ?? '';
    if (selfId.length > 0 && targetId === selfId) {
      throw new AssistantPolicyError(isEn ? 'Cannot modify relation with yourself.' : '不能修改自己的联系人关系。');
    }
    const act: string = MeetingAssistantTools.optionalTextArg(args, 'action', 16, 'update').toLowerCase();
    const contacts: Array<ContactUser> = executor.getContacts();
    let existing: ContactUser | null = null;
    for (let i: number = 0; i < contacts.length; i++) {
      if (contacts[i].userId === targetId) {
        existing = contacts[i];
        break;
      }
    }
    const rawDisplay: string = MeetingAssistantTools.resolveTargetDisplayName(executor, targetId);
    const displayName: string = SafeLogRedactor.redactText(rawDisplay);

    if (act === 'remove') {
      if (existing === null) {
        throw new AssistantPolicyError(isEn ? 'Target user is not in your contacts.' : '该用户不在您的好友列表中。');
      }
      const rmNorm: Record<string, Object> = {};
      rmNorm['action'] = 'remove';
      rmNorm['target_user_id'] = targetId;
      rmNorm['display_name'] = displayName;
      return {
        id: util.generateRandomUUID(true),
        toolId: 'update_contact_relation',
        preview: isEn ? `Remove contact ${displayName}` : `删除联系人 ${displayName}`,
        argsJson: JSON.stringify(rmNorm),
        toolCallId: toolCallId
      };
    }

    if (act !== 'update') {
      throw new AssistantPolicyError(isEn ? 'Unsupported contact relation action.' : '不支持的联系人关系操作。');
    }

    const norm: Record<string, Object> = {};
    norm['action'] = 'update';
    norm['target_user_id'] = targetId;
    norm['display_name'] = displayName;
    const changes: Array<string> = [];

    if (MeetingAssistantTools.hasArg(args, 'is_favorite')) {
      const fav: boolean = MeetingAssistantTools.requireBoolArg(args, 'is_favorite');
      norm['is_favorite'] = fav;
      changes.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Starred' : '星标',
          MeetingAssistantTools.yesNoLabel(executor.isStarredContact(targetId)),
          MeetingAssistantTools.yesNoLabel(fav)
        )
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'remark')) {
      const remark: string = MeetingAssistantTools.optionalTextArg(args, 'remark', 64);
      norm['remark'] = remark;
      const oldRemark: string = existing !== null && existing.remark.trim().length > 0
        ? SafeLogRedactor.redactText(existing.remark.trim())
        : (isEn ? 'None' : '无');
      const nextRemark: string = remark.length > 0
        ? SafeLogRedactor.redactText(remark)
        : (isEn ? 'Cleared' : '已清空');
      changes.push(
        MeetingAssistantTools.formatPrefDiff(isEn ? 'Remark' : '备注', oldRemark, nextRemark)
      );
    }

    if (MeetingAssistantTools.hasArg(args, 'is_blocked')) {
      const blocked: boolean = MeetingAssistantTools.requireBoolArg(args, 'is_blocked');
      norm['is_blocked'] = blocked;
      changes.push(
        AppStrings.format('tool_preview_contact_block', displayName, MeetingAssistantTools.yesNoLabel(blocked))
      );
    }

    const hasReplace: boolean =
      MeetingAssistantTools.hasArg(args, 'group_ids') ||
      MeetingAssistantTools.hasArg(args, 'group_names');
    const hasDelta: boolean =
      MeetingAssistantTools.hasArg(args, 'add_group_ids') ||
      MeetingAssistantTools.hasArg(args, 'add_group_names') ||
      MeetingAssistantTools.hasArg(args, 'remove_group_ids') ||
      MeetingAssistantTools.hasArg(args, 'remove_group_names');
    if (hasReplace && hasDelta) {
      throw new AssistantPolicyError(isEn
        ? 'Cannot combine group_ids/group_names with add/remove group fields.'
        : '不能同时使用全量分组替换与增量增删分组字段。');
    }

    if (hasReplace || hasDelta) {
      const groups: Array<GroupInfo> = executor.getGroups();
      const resolveTokens = (argKey: string, byName: boolean): Array<string> => {
        const tokens: Array<string> = MeetingAssistantTools.requireStringArrayArg(args, argKey, 30, 64);
        const ids: Array<string> = [];
        for (let i: number = 0; i < tokens.length; i++) {
          const grp: GroupInfo = MeetingAssistantTools.findGroup(
            groups,
            byName ? '' : tokens[i],
            byName ? tokens[i] : ''
          );
          if (ids.indexOf(grp.groupId) < 0) {
            ids.push(grp.groupId);
          }
        }
        return ids;
      };

      const nextGroupIds: Set<string> = new Set<string>();
      if (hasReplace) {
        if (MeetingAssistantTools.hasArg(args, 'group_ids')) {
          const ids: Array<string> = resolveTokens('group_ids', false);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.add(ids[i]);
          }
        }
        if (MeetingAssistantTools.hasArg(args, 'group_names')) {
          const ids: Array<string> = resolveTokens('group_names', true);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.add(ids[i]);
          }
        }
      } else {
        const existingGroupIds: Array<string> = existing?.groupIds ?? [];
        for (let i: number = 0; i < existingGroupIds.length; i++) {
          const gid: string = existingGroupIds[i].trim();
          if (gid.length > 0) {
            nextGroupIds.add(gid);
          }
        }
        if (MeetingAssistantTools.hasArg(args, 'add_group_ids')) {
          const ids: Array<string> = resolveTokens('add_group_ids', false);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.add(ids[i]);
          }
        }
        if (MeetingAssistantTools.hasArg(args, 'add_group_names')) {
          const ids: Array<string> = resolveTokens('add_group_names', true);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.add(ids[i]);
          }
        }
        if (MeetingAssistantTools.hasArg(args, 'remove_group_ids')) {
          const ids: Array<string> = resolveTokens('remove_group_ids', false);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.delete(ids[i]);
          }
        }
        if (MeetingAssistantTools.hasArg(args, 'remove_group_names')) {
          const ids: Array<string> = resolveTokens('remove_group_names', true);
          for (let i: number = 0; i < ids.length; i++) {
            nextGroupIds.delete(ids[i]);
          }
        }
      }

      const finalIds: Array<string> = Array.from(nextGroupIds);
      norm['group_ids'] = finalIds;
      const groupNameMap: Map<string, string> = new Map<string, string>();
      for (let i: number = 0; i < groups.length; i++) {
        groupNameMap.set(groups[i].groupId, groups[i].groupName);
      }
      const labels: Array<string> = [];
      for (let i: number = 0; i < finalIds.length; i++) {
        const gName: string | undefined = groupNameMap.get(finalIds[i]);
        labels.push(SafeLogRedactor.redactText(gName !== undefined ? gName : finalIds[i]));
      }
      changes.push(
        (isEn ? 'Groups: ' : '所属分组：') +
        (labels.length === 0 ? (isEn ? 'None' : '无') : labels.join(isEn ? ', ' : '、'))
      );
    }

    if (changes.length === 0) {
      throw new AssistantPolicyError(isEn ? 'At least one contact field update is required.' : '请至少提供一项联系人属性变更。');
    }
    const header: string = isEn ? `Update contact ${displayName}:` : `更新联系人 ${displayName}：`;
    return {
      id: util.generateRandomUUID(true),
      toolId: 'update_contact_relation',
      preview: `${header}\n${changes.join('\n')}`,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static prepareManageContactRequest(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    MeetingAssistantTools.assertOnlyKeys(args, [
      'action',
      'target_user_id',
      'account_or_keyword',
      'greeting',
      'request_id',
      'from_user_id'
    ]);
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const act: string = MeetingAssistantTools.requireTextArg(args, 'action', 16, false).toLowerCase();
    const norm: Record<string, Object> = {};
    norm['action'] = act;

    if (act === 'send') {
      const targetId: string = MeetingAssistantTools.optionalTextArg(args, 'target_user_id', 128);
      const keyword: string = MeetingAssistantTools.optionalTextArg(args, 'account_or_keyword', 128);
      const greeting: string = MeetingAssistantTools.optionalTextArg(args, 'greeting', 120);
      if (targetId.length === 0 && keyword.length === 0) {
        throw new AssistantPolicyError(isEn ? 'target_user_id or account_or_keyword is required.' : '请提供目标用户 ID 或搜索关键词。');
      }
      if (greeting.length > 0) {
        norm['greeting'] = greeting;
      }
      if (targetId.length > 0) {
        const selfId: string = executor.getProfile()?.userId.trim() ?? '';
        if (selfId.length > 0 && targetId === selfId) {
          throw new AssistantPolicyError(isEn ? 'Cannot send contact request to yourself.' : '不能向自己发送好友申请。');
        }
        const contacts: Array<ContactUser> = executor.getContacts();
        for (let i: number = 0; i < contacts.length; i++) {
          if (contacts[i].userId === targetId) {
            throw new AssistantPolicyError(isEn ? 'Target user is already in your contacts.' : '该用户已经是您的好友。');
          }
        }
        const safeName: string = SafeLogRedactor.redactText(
          MeetingAssistantTools.resolveTargetDisplayName(executor, targetId)
        );
        norm['target_user_id'] = targetId;
        norm['display_name'] = safeName;
        const preview: string = greeting.length > 0
          ? (isEn ? `Send friend request to ${safeName} (${SafeLogRedactor.redactText(greeting)})` : `向 ${safeName} 发送好友申请（附言：${SafeLogRedactor.redactText(greeting)}）`)
          : (isEn ? `Send friend request to ${safeName}` : `向 ${safeName} 发送好友申请`);
        return {
          id: util.generateRandomUUID(true),
          toolId: 'manage_contact_request',
          preview: preview,
          argsJson: JSON.stringify(norm),
          toolCallId: toolCallId
        };
      }
      norm['account_or_keyword'] = keyword;
      const safeKw: string = SafeLogRedactor.redactText(keyword);
      const preview: string = greeting.length > 0
        ? (isEn ? `Send friend request to "${safeKw}" (${SafeLogRedactor.redactText(greeting)})` : `向账号「${safeKw}」发送好友申请（附言：${SafeLogRedactor.redactText(greeting)}）`)
        : (isEn ? `Send friend request to "${safeKw}"` : `向账号「${safeKw}」发送好友申请`);
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_request',
        preview: preview,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    if (act === 'accept' || act === 'reject') {
      const reqId: string = MeetingAssistantTools.optionalTextArg(args, 'request_id', 128);
      const fromId: string = MeetingAssistantTools.optionalTextArg(args, 'from_user_id', 128);
      if (reqId.length === 0 && fromId.length === 0) {
        throw new AssistantPolicyError(isEn ? 'request_id or from_user_id is required.' : '请提供 request_id 或 from_user_id。');
      }
      const reqs: Array<FriendRequestItem> = executor.getContactRequests();
      let matched: FriendRequestItem | null = null;
      for (let i: number = 0; i < reqs.length; i++) {
        const r: FriendRequestItem = reqs[i];
        if (r.handleResult !== FriendRequestStatus.PENDING) {
          continue;
        }
        if (reqId.length > 0 ? r.requestId === reqId : r.fromUserId === fromId) {
          matched = r;
          break;
        }
      }
      if (matched === null) {
        throw new AssistantPolicyError(isEn ? 'Pending contact request not found.' : '未找到待处理的对应好友申请。');
      }
      const peerRaw: string = matched.fromNickname.trim().length > 0
        ? matched.fromNickname.trim()
        : (matched.fromUserId.trim().length > 0 ? matched.fromUserId.trim() : matched.requestId);
      const peerName: string = SafeLogRedactor.redactText(peerRaw);
      norm['request_id'] = matched.requestId;
      norm['peer_name'] = peerName;
      const preview: string = act === 'accept'
        ? (isEn ? `Accept friend request from ${peerName}` : `同意来自 ${peerName} 的好友申请`)
        : (isEn ? `Reject friend request from ${peerName}` : `拒绝来自 ${peerName} 的好友申请`);
      return {
        id: util.generateRandomUUID(true),
        toolId: 'manage_contact_request',
        preview: preview,
        argsJson: JSON.stringify(norm),
        toolCallId: toolCallId
      };
    }

    throw new AssistantPolicyError(isEn ? 'Unsupported contact request action.' : '不支持的好友申请操作。');
  }

  private static prepareUpdateMyProfile(
    args: Record<string, Object>,
    toolCallId: string,
    executor: AssistantHostExecutor
  ): PreparedAssistantAction {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    if (
      args['employee_no'] !== undefined ||
      args['employeeNo'] !== undefined ||
      args['job_title'] !== undefined ||
      args['jobTitle'] !== undefined
    ) {
      throw new AssistantPolicyError(isEn ? 'Employee ID and job title cannot be self-edited.' : '工号与职位不支持个人自助修改。');
    }
    MeetingAssistantTools.assertOnlyKeys(args, ['nickname', 'email', 'phone', 'signature', 'bio']);
    const cur: UserProfile | null = executor.getProfile();
    const norm: Record<string, Object> = {};
    const changes: Array<string> = [];

    if (MeetingAssistantTools.hasArg(args, 'nickname')) {
      const nick: string = MeetingAssistantTools.requireTextArg(args, 'nickname', 64, false);
      norm['nickname'] = nick;
      changes.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Nickname' : '昵称',
          SafeLogRedactor.redactText(cur?.nickname ?? ''),
          SafeLogRedactor.redactText(nick)
        )
      );
    }
    if (MeetingAssistantTools.hasArg(args, 'email')) {
      const email: string = MeetingAssistantTools.optionalTextArg(args, 'email', 128);
      norm['email'] = email;
      changes.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Email' : '邮箱',
          SafeLogRedactor.redactText(cur?.email ?? ''),
          email.length > 0 ? SafeLogRedactor.redactText(email) : (isEn ? 'Cleared' : '已清空')
        )
      );
    }
    if (MeetingAssistantTools.hasArg(args, 'phone')) {
      const phone: string = MeetingAssistantTools.optionalTextArg(args, 'phone', 32);
      norm['phone'] = phone;
      changes.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Phone' : '手机号',
          SafeLogRedactor.redactText(cur?.phoneNumber ?? ''),
          phone.length > 0 ? SafeLogRedactor.redactText(phone) : (isEn ? 'Cleared' : '已清空')
        )
      );
    }
    const sigKey: string = MeetingAssistantTools.hasArg(args, 'signature')
      ? 'signature'
      : (MeetingAssistantTools.hasArg(args, 'bio') ? 'bio' : '');
    if (sigKey.length > 0) {
      const sig: string = MeetingAssistantTools.optionalTextArg(args, sigKey, 128);
      norm['signature'] = sig;
      changes.push(
        MeetingAssistantTools.formatPrefDiff(
          isEn ? 'Signature' : '个性签名',
          SafeLogRedactor.redactText(cur?.signature ?? ''),
          sig.length > 0 ? SafeLogRedactor.redactText(sig) : (isEn ? 'Cleared' : '已清空')
        )
      );
    }

    if (changes.length === 0) {
      throw new AssistantPolicyError(isEn ? 'At least one profile field is required.' : '请至少提供一项需要修改的个人资料字段。');
    }
    const header: string = isEn ? 'Update my profile:' : '修改个人资料：';
    return {
      id: util.generateRandomUUID(true),
      toolId: 'update_my_profile',
      preview: `${header}\n${changes.join('\n')}`,
      argsJson: JSON.stringify(norm),
      toolCallId: toolCallId
    };
  }

  private static findGroup(groups: Array<GroupInfo>, groupId: string, groupName: string): GroupInfo {
    const cleanId: string = groupId.trim();
    const cleanName: string = groupName.trim();
    if (cleanId.length > 0) {
      for (let i: number = 0; i < groups.length; i++) {
        if (groups[i].groupId === cleanId) {
          return groups[i];
        }
      }
      throw new AssistantPolicyError(`Contact group not found: ${cleanId}`);
    }
    if (cleanName.length > 0) {
      const lower: string = cleanName.toLowerCase();
      const matches: Array<GroupInfo> = [];
      for (let i: number = 0; i < groups.length; i++) {
        if (groups[i].groupName.trim().toLowerCase() === lower) {
          matches.push(groups[i]);
        }
      }
      if (matches.length !== 1) {
        throw new AssistantPolicyError(`Contact group "${cleanName}" not found or ambiguous.`);
      }
      return matches[0];
    }
    throw new AssistantPolicyError('group_id or group name is required.');
  }

  private static resolveTimeZoneId(raw: string): string {
    const trimmed: string = raw.trim();
    if (trimmed.length === 0) {
      return 'Asia/Shanghai';
    }
    if (MeetingAssistantTools.hasInvalidControlChars(trimmed, false) || trimmed.length > 64) {
      throw new AssistantPolicyError('Invalid time_zone format.');
    }
    return trimmed;
  }

  private static daysInMonth(year: number, month: number): number {
    if (month === 2) {
      const leap: boolean = (year % 4 === 0 && year % 100 !== 0) || (year % 400 === 0);
      return leap ? 29 : 28;
    }
    if (month === 4 || month === 6 || month === 9 || month === 11) {
      return 30;
    }
    return 31;
  }

  private static parseOffsetMinutes(offsetToken: string): number | null {
    const lower: string = offsetToken.toLowerCase();
    if (lower === 'z') {
      return 0;
    }
    const sign: number = offsetToken.startsWith('-') ? -1 : 1;
    const body: string = offsetToken.substring(1).split(':').join('');
    if (body.length !== 2 && body.length !== 4) {
      return null;
    }
    const hh: number = Number(body.substring(0, 2));
    const mm: number = body.length === 4 ? Number(body.substring(2, 4)) : 0;
    if (!Number.isInteger(hh) || !Number.isInteger(mm) || hh > 14 || mm > 59) {
      return null;
    }
    return sign * (hh * 60 + mm);
  }

  private static resolveZoneOffsetMinutes(timeZoneId: string): number | null {
    const clean: string = timeZoneId.trim();
    if (clean === 'UTC' || clean === 'GMT' || clean === 'Etc/UTC') {
      return 0;
    }
    if (clean === 'Asia/Shanghai' || clean === 'Asia/Hong_Kong' || clean === 'Asia/Taipei' || clean === 'Asia/Singapore') {
      return 8 * 60;
    }
    if (clean === 'Asia/Tokyo' || clean === 'Asia/Seoul') {
      return 9 * 60;
    }
    const match: RegExpExecArray | null = /^(?:UTC|GMT)?([+-][0-9]{1,2}(?::?[0-9]{2})?)$/i.exec(clean);
    if (match !== null) {
      return MeetingAssistantTools.parseOffsetMinutes(match[1]);
    }
    return null;
  }

  private static parseFlexibleTimestamp(rawVal: Object, timeZoneId: string, referenceSec: number): number {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const invalidMsg: string = isEn
      ? 'Invalid timestamp format. Expected ISO-8601 or YYYY-MM-DD HH:mm.'
      : '时间格式无效，请使用 ISO-8601 或 YYYY-MM-DD HH:mm 格式。';

    const directNum: number | null = (typeof rawVal === 'number' && Number.isFinite(rawVal) && Number.isInteger(rawVal))
      ? rawVal
      : null;
    if (directNum !== null) {
      if (directNum <= 0) {
        throw new AssistantPolicyError(invalidMsg);
      }
      return directNum > 32503680000 ? Math.floor(directNum / 1000) : directNum;
    }

    if (typeof rawVal !== 'string') {
      throw new AssistantPolicyError(invalidMsg);
    }
    const raw: string = (rawVal as string).trim();
    if (raw.length === 0 || raw.length > 64 || MeetingAssistantTools.hasInvalidControlChars(raw, false)) {
      throw new AssistantPolicyError(invalidMsg);
    }
    if (/^[0-9]+$/.test(raw)) {
      const n: number = Number(raw);
      if (!Number.isFinite(n) || n <= 0) {
        throw new AssistantPolicyError(invalidMsg);
      }
      return n > 32503680000 ? Math.floor(n / 1000) : n;
    }

    const dateOnlyMatch: RegExpExecArray | null = /^([0-9]{4})[-/]([0-9]{2})[-/]([0-9]{2})$/.exec(raw);
    if (dateOnlyMatch !== null) {
      const year: number = Number(dateOnlyMatch[1]);
      const month: number = Number(dateOnlyMatch[2]);
      const day: number = Number(dateOnlyMatch[3]);
      if (month < 1 || month > 12 || day < 1 || day > MeetingAssistantTools.daysInMonth(year, month)) {
        throw new AssistantPolicyError(invalidMsg);
      }
      let hh: number = 9;
      let mi: number = 0;
      let ss: number = 0;
      if (referenceSec > 0) {
        const refDate: Date = new Date(referenceSec * 1000);
        hh = refDate.getHours();
        mi = refDate.getMinutes();
        ss = refDate.getSeconds();
      }
      const fixedZoneOffset: number | null = MeetingAssistantTools.resolveZoneOffsetMinutes(timeZoneId);
      const sec: number = fixedZoneOffset !== null
        ? Math.floor((Date.UTC(year, month - 1, day, hh, mi, ss) - fixedZoneOffset * 60000) / 1000)
        : Math.floor(new Date(year, month - 1, day, hh, mi, ss).getTime() / 1000);
      if (!Number.isFinite(sec) || sec <= 0) {
        throw new AssistantPolicyError(invalidMsg);
      }
      return sec;
    }

    const dtMatch: RegExpExecArray | null =
      /^([0-9]{4})[-/]([0-9]{2})[-/]([0-9]{2})[T ]([0-9]{2}):([0-9]{2})(?::([0-9]{2})(?:\.[0-9]{1,3})?)?(Z|[+-][0-9]{2}:?[0-9]{2}|[+-][0-9]{2})?$/i.exec(raw);
    if (dtMatch === null) {
      throw new AssistantPolicyError(invalidMsg);
    }
    const year: number = Number(dtMatch[1]);
    const month: number = Number(dtMatch[2]);
    const day: number = Number(dtMatch[3]);
    const hour: number = Number(dtMatch[4]);
    const minute: number = Number(dtMatch[5]);
    const second: number = dtMatch[6] !== undefined ? Number(dtMatch[6]) : 0;
    const offsetStr: string | undefined = dtMatch[7];

    if (
      month < 1 || month > 12 ||
      day < 1 || day > MeetingAssistantTools.daysInMonth(year, month) ||
      hour < 0 || hour > 23 ||
      minute < 0 || minute > 59 ||
      second < 0 || second > 59
    ) {
      throw new AssistantPolicyError(invalidMsg);
    }

    if (offsetStr !== undefined && offsetStr.length > 0) {
      const offsetMins: number | null = MeetingAssistantTools.parseOffsetMinutes(offsetStr);
      if (offsetMins === null) {
        throw new AssistantPolicyError(invalidMsg);
      }
      const utcMs: number = Date.UTC(year, month - 1, day, hour, minute, second) - offsetMins * 60000;
      const sec: number = Math.floor(utcMs / 1000);
      if (!Number.isFinite(sec) || sec <= 0) {
        throw new AssistantPolicyError(invalidMsg);
      }
      return sec;
    }

    const fixedZoneOffset: number | null = MeetingAssistantTools.resolveZoneOffsetMinutes(timeZoneId);
    const localSec: number = fixedZoneOffset !== null
      ? Math.floor((Date.UTC(year, month - 1, day, hour, minute, second) - fixedZoneOffset * 60000) / 1000)
      : Math.floor(new Date(year, month - 1, day, hour, minute, second).getTime() / 1000);
    if (!Number.isFinite(localSec) || localSec <= 0) {
      throw new AssistantPolicyError(invalidMsg);
    }
    return localSec;
  }

  private static formatLocalTimestamp(epochSeconds: number, timeZoneId: string): string {
    const offsetMins: number | null = MeetingAssistantTools.resolveZoneOffsetMinutes(timeZoneId);
    const d: Date = offsetMins !== null
      ? new Date((epochSeconds + offsetMins * 60) * 1000)
      : new Date(epochSeconds * 1000);
    const useUtcGetters: boolean = offsetMins !== null;
    const yyyy: number = useUtcGetters ? d.getUTCFullYear() : d.getFullYear();
    const mm: number = (useUtcGetters ? d.getUTCMonth() : d.getMonth()) + 1;
    const dd: number = useUtcGetters ? d.getUTCDate() : d.getDate();
    const hh: number = useUtcGetters ? d.getUTCHours() : d.getHours();
    const mi: number = useUtcGetters ? d.getUTCMinutes() : d.getMinutes();
    const p2 = (n: number): string => n < 10 ? `0${n}` : String(n);
    return `${yyyy}-${p2(mm)}-${p2(dd)} ${p2(hh)}:${p2(mi)}`;
  }

  private static parseRepeatRule(
    args: Record<string, Object>,
    startSeconds: number,
    timeZoneId: string
  ): RepeatRuleSpec {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const rawType: string = MeetingAssistantTools.optionalTextArg(args, 'repeat_type', 24).toLowerCase();
    let type: string;
    if (rawType.length === 0 || rawType === 'none' || rawType === 'once') {
      type = 'None';
    } else if (rawType === 'daily' || rawType === 'everyday') {
      type = 'Daily';
    } else if (rawType === 'weekly') {
      type = 'Weekly';
    } else if (rawType === 'weekday' || rawType === 'weekdays' || rawType === 'workday') {
      type = 'WeekDay';
    } else if (rawType === 'monthly') {
      type = 'Monthly';
    } else if (rawType === 'custom') {
      type = 'Custom';
    } else {
      throw new AssistantPolicyError(isEn ? 'Unsupported repeat_type.' : '不支持的 repeat_type 重复类型。');
    }

    const hasUnit: boolean = MeetingAssistantTools.hasArg(args, 'repeat_unit');
    const hasInterval: boolean = MeetingAssistantTools.hasArg(args, 'repeat_interval');
    const hasDays: boolean = MeetingAssistantTools.hasArg(args, 'repeat_days_of_week');
    const hasEnd: boolean = MeetingAssistantTools.hasArg(args, 'repeat_end_time');
    const hasTimes: boolean = MeetingAssistantTools.hasArg(args, 'repeat_times');
    const reqInterval: number = hasInterval ? MeetingAssistantTools.requireExactIntArg(args, 'repeat_interval') : 0;

    let unit: string = '';
    if (type !== 'Custom' && (hasUnit || hasDays || hasTimes || reqInterval > 1)) {
      if (!hasUnit) {
        if (type === 'Daily') {
          unit = 'Day';
        } else if (type === 'Monthly') {
          unit = 'Month';
        } else {
          unit = 'Week';
        }
      }
      type = 'Custom';
    }

    let endSec: number = 0;
    if (hasEnd) {
      const rawEnd: Object | undefined = args['repeat_end_time'];
      if (rawEnd !== undefined && rawEnd !== null) {
        endSec = MeetingAssistantTools.parseFlexibleTimestamp(rawEnd, timeZoneId, startSeconds);
        if (startSeconds > 0 && endSec < startSeconds) {
          throw new AssistantPolicyError(isEn ? 'repeat_end_time must not precede start_time.' : 'repeat_end_time 不能早于会议开始时间。');
        }
      }
    }

    let interval: number = type === 'None' ? 0 : 1;
    let times: number = 0;
    const days: Array<number> = [];
    if (type === 'Custom') {
      if (unit.length === 0) {
        const rawUnit: string = hasUnit ? MeetingAssistantTools.requireTextArg(args, 'repeat_unit', 16, false).toLowerCase() : '';
        if (rawUnit.length === 0) {
          unit = hasDays ? 'Week' : 'Day';
        } else if (rawUnit === 'day' || rawUnit === 'days' || rawUnit === 'daily') {
          unit = 'Day';
        } else if (rawUnit === 'week' || rawUnit === 'weeks' || rawUnit === 'weekly') {
          unit = 'Week';
        } else if (rawUnit === 'month' || rawUnit === 'months' || rawUnit === 'monthly') {
          unit = 'Month';
        } else {
          throw new AssistantPolicyError(isEn ? 'Invalid repeat_unit.' : '无效的 repeat_unit 单位。');
        }
      }
      interval = hasInterval ? reqInterval : 1;
      if (interval < 1 || interval > 365) {
        throw new AssistantPolicyError(isEn ? 'repeat_interval must be between 1 and 365.' : 'repeat_interval 需在 1~365 之间。');
      }
      if (hasTimes) {
        times = MeetingAssistantTools.requireExactIntArg(args, 'repeat_times');
        if (times < 1 || times > 1000) {
          throw new AssistantPolicyError(isEn ? 'repeat_times must be between 1 and 1000.' : 'repeat_times 需在 1~1000 之间。');
        }
      }
      if (hasDays) {
        const rawDaysVal: Object | undefined = args['repeat_days_of_week'];
        if (!Array.isArray(rawDaysVal)) {
          throw new AssistantPolicyError(isEn ? 'repeat_days_of_week must be an array.' : 'repeat_days_of_week 必须是整数数组。');
        }
        const daysArr: Array<Object> = rawDaysVal as Array<Object>;
        for (let i: number = 0; i < daysArr.length; i++) {
          let d: number | null = MeetingAssistantTools.parseExactIntValue(daysArr[i]);
          if (d === null) {
            throw new AssistantPolicyError(isEn ? 'Invalid day of week.' : 'repeat_days_of_week 包含非法星期值。');
          }
          if (d === 7) {
            d = 0;
          }
          if (d < 0 || d > 6) {
            throw new AssistantPolicyError(isEn ? 'Day of week must be 0..7.' : '星期取值需为 0~7。');
          }
          if (days.indexOf(d) < 0) {
            days.push(d);
          }
        }
        days.sort((a: number, b: number): number => a - b);
      }
    }

    let summary: string;
    if (type === 'None') {
      summary = isEn ? 'No repeat' : '不重复';
    } else if (type === 'Daily') {
      summary = isEn ? 'Daily' : '每天';
    } else if (type === 'Weekly') {
      summary = isEn ? 'Weekly' : '每周';
    } else if (type === 'WeekDay') {
      summary = isEn ? 'Weekdays' : '工作日';
    } else if (type === 'Monthly') {
      summary = isEn ? 'Monthly' : '每月';
    } else if (unit === 'Week') {
      summary = isEn ? `Every ${interval} week(s)` : `每 ${interval} 周`;
    } else if (unit === 'Month') {
      summary = isEn ? `Every ${interval} month(s)` : `每 ${interval} 月`;
    } else {
      summary = isEn ? `Every ${interval} day(s)` : `每 ${interval} 天`;
    }

    return {
      type: type,
      unit: unit,
      interval: interval,
      endSeconds: endSec,
      times: times,
      days: days,
      summary: summary
    };
  }

  private static executeSearchContacts(
    args: Record<string, Object>,
    executor: AssistantHostExecutor
  ): string {
    const q: string = MeetingAssistantTools.optionalTextArg(args, 'query', 128).toLowerCase();
    const favOnly: boolean = MeetingAssistantTools.optionalBoolArg(args, 'favorites_only', false);
    const groupIdFilter: string = MeetingAssistantTools.optionalTextArg(args, 'group_id', 64);
    const groupNameFilter: string = MeetingAssistantTools.optionalTextArg(args, 'group_name', 64).toLowerCase();
    const deptIdFilter: string = MeetingAssistantTools.optionalTextArg(args, 'dept_id', 64);
    const limit: number = MeetingAssistantTools.optionalBoundedInt(args, 'limit', 25, 1, 50);

    const restrictedList: Array<string> = executor.getRestrictedDeptIds?.() ?? [];
    if (deptIdFilter.length > 0 && restrictedList.indexOf(deptIdFilter) >= 0) {
      const restrictedOut: Record<string, Object> = {};
      restrictedOut['contacts'] = [];
      restrictedOut['membersRestricted'] = true;
      return JSON.stringify(restrictedOut);
    }

    let resolvedGroupId: string = groupIdFilter;
    if (resolvedGroupId.length === 0 && groupNameFilter.length > 0) {
      const groups: Array<GroupInfo> = executor.getGroups();
      for (let i: number = 0; i < groups.length; i++) {
        if (groups[i].groupName.trim().toLowerCase() === groupNameFilter) {
          resolvedGroupId = groups[i].groupId;
          break;
        }
      }
      if (resolvedGroupId.length === 0) {
        resolvedGroupId = '__missing__';
      }
    }

    const seenIds: Set<string> = new Set<string>();
    const matched: Array<Record<string, Object>> = [];
    const contacts: Array<ContactUser> = executor.getContacts();
    for (let i: number = 0; i < contacts.length; i++) {
      const c: ContactUser = contacts[i];
      const starred: boolean = executor.isStarredContact(c.userId);
      if (favOnly && !starred) {
        continue;
      }
      if (deptIdFilter.length > 0 && c.departmentId !== deptIdFilter) {
        continue;
      }
      if (resolvedGroupId.length > 0) {
        const gIds: Array<string> = c.groupIds ?? [];
        if (gIds.indexOf(resolvedGroupId) < 0) {
          continue;
        }
      }
      const hay: string = `${c.userId} ${c.nickname} ${c.remark} ${c.departmentName} ${c.email} ${c.phoneNumber}`.toLowerCase();
      if (q.length > 0 && hay.indexOf(q) < 0) {
        continue;
      }
      seenIds.add(c.userId);
      const row: Record<string, Object> = {};
      row['userId'] = c.userId;
      row['nickname'] = SafeLogRedactor.redactText(c.nickname);
      row['remark'] = SafeLogRedactor.redactText(c.remark);
      row['departmentName'] = SafeLogRedactor.redactText(c.departmentName);
      row['isStarred'] = starred;
      row['isBlocked'] = c.isBlocked === true;
      matched.push(row);
      if (matched.length >= limit) {
        return JSON.stringify(matched);
      }
    }

    if (!favOnly && resolvedGroupId.length === 0) {
      const orgMembers: Array<OrgMember> = deptIdFilter.length > 0
        ? executor.getDeptMembers(deptIdFilter)
        : MeetingAssistantTools.collectAllOrgMembers(executor.getDepartments());
      for (let i: number = 0; i < orgMembers.length; i++) {
        const m: OrgMember = orgMembers[i];
        if (seenIds.has(m.userId)) {
          continue;
        }
        const hay: string = `${m.userId} ${m.nickname} ${m.departmentName} ${m.position} ${m.email} ${m.phoneNumber}`.toLowerCase();
        if (q.length > 0 && hay.indexOf(q) < 0) {
          continue;
        }
        seenIds.add(m.userId);
        const row: Record<string, Object> = {};
        row['userId'] = m.userId;
        row['nickname'] = SafeLogRedactor.redactText(m.nickname);
        row['remark'] = '';
        row['departmentName'] = SafeLogRedactor.redactText(m.departmentName);
        row['position'] = SafeLogRedactor.redactText(m.position);
        row['isStarred'] = executor.isStarredContact(m.userId);
        row['isBlocked'] = false;
        matched.push(row);
        if (matched.length >= limit) {
          break;
        }
      }
    }
    return JSON.stringify(matched);
  }

  private static collectAllOrgMembers(depts: Array<OrgDepartment>): Array<OrgMember> {
    const out: Array<OrgMember> = [];
    for (let i: number = 0; i < depts.length; i++) {
      const d: OrgDepartment = depts[i];
      for (let j: number = 0; j < d.members.length; j++) {
        out.push(d.members[j]);
      }
      if (d.childDepartments.length > 0) {
        const sub: Array<OrgMember> = MeetingAssistantTools.collectAllOrgMembers(d.childDepartments);
        for (let k: number = 0; k < sub.length; k++) {
          out.push(sub[k]);
        }
      }
    }
    return out;
  }

  private static resolveTargetDisplayName(executor: AssistantHostExecutor, targetId: string): string {
    const contacts: Array<ContactUser> = executor.getContacts();
    for (let i: number = 0; i < contacts.length; i++) {
      if (contacts[i].userId === targetId) {
        if (contacts[i].remark.trim().length > 0) {
          return contacts[i].remark.trim();
        }
        if (contacts[i].nickname.trim().length > 0) {
          return contacts[i].nickname.trim();
        }
      }
    }
    const members: Array<OrgMember> = MeetingAssistantTools.collectAllOrgMembers(executor.getDepartments());
    for (let i: number = 0; i < members.length; i++) {
      if (members[i].userId === targetId && members[i].nickname.trim().length > 0) {
        return members[i].nickname.trim();
      }
    }
    return targetId;
  }

  private static defaultMeetingTitle(executor: AssistantHostExecutor, isQuick: boolean): string {
    const p: UserProfile | null = executor.getProfile();
    const owner: string = p !== null && p.nickname.trim().length > 0 ? p.nickname.trim() : '';
    if (owner.length > 0) {
      return isQuick ? `${owner}的快速会议` : `${owner}的会议`;
    }
    return isQuick ? 'Quick Meeting' : 'Cohavora Meeting';
  }

  private static buildToolDescriptor(meta: AssistantToolMeta): Record<string, Object> {
    const props: Record<string, Object> = {};
    const required: Array<string> = [];
    const addField = (
      key: string,
      fieldType: string,
      isRequired: boolean = false,
      choices?: Array<string>
    ): void => {
      const prop: Record<string, Object> = {};
      prop['type'] = fieldType;
      if (choices !== undefined && choices.length > 0) {
        prop['enum'] = choices;
      }
      props[key] = prop;
      if (isRequired) {
        required.push(key);
      }
    };
    const addArrayField = (key: string, itemType: string): void => {
      const items: Record<string, Object> = {};
      items['type'] = itemType;
      const prop: Record<string, Object> = {};
      prop['type'] = 'array';
      prop['items'] = items;
      props[key] = prop;
    };
    const addScheduleFields = (): void => {
      addField('title', 'string');
      addField('start_time', 'string');
      addField('duration_minutes', 'integer');
      addField('time_zone', 'string');
      addField('password', 'string');
      addField('repeat_type', 'string', false, ['None', 'Daily', 'Weekly', 'WeekDay', 'Monthly', 'Custom']);
      addField('repeat_unit', 'string', false, ['Day', 'Week', 'Month']);
      addField('repeat_interval', 'integer');
      addArrayField('repeat_days_of_week', 'integer');
      addField('repeat_end_time', 'string');
      addField('repeat_times', 'integer');
      addField('disable_camera_on_join', 'boolean');
      addField('disable_microphone_on_join', 'boolean');
      addField('allow_early_join', 'boolean');
      addArrayField('invitee_user_ids', 'string');
    };

    const id: string = meta.id;
    if (id === 'get_recent_chat' || id === 'get_recent_transcripts' || id === 'list_scheduled_meetings') {
      addField('limit', 'integer');
    } else if (id === 'get_scheduled_meeting_detail') {
      addField('meeting_id', 'string', true);
    } else if (id === 'search_contacts') {
      addField('query', 'string');
      addField('limit', 'integer');
      addField('favorites_only', 'boolean');
      addField('group_id', 'string');
      addField('group_name', 'string');
      addField('dept_id', 'string');
    } else if (id === 'list_contact_groups') {
      addField('include_members', 'boolean');
    } else if (id === 'list_org_departments') {
      addField('dept_id', 'string');
      addField('dept_name', 'string');
    } else if (id === 'list_contact_requests') {
      addField('status', 'string', false, ['all', 'pending', 'accepted', 'rejected']);
      addField('direction', 'string', false, ['all', 'incoming', 'outgoing']);
    } else if (id === 'get_my_profile') {
      addField('refresh', 'boolean');
    } else if (id === 'set_microphone_muted') {
      addField('muted', 'boolean', true);
    } else if (id === 'set_camera_enabled') {
      addField('enabled', 'boolean', true);
    } else if (id === 'send_meeting_chat') {
      addField('message', 'string', true);
    } else if (id === 'control_collaboration_state') {
      addField('action', 'string', true, ['stop_screen_share', 'activate_whiteboard', 'set_screen_share_quality']);
      addField('resolution', 'string', false, ['1080p', '1440p']);
      addField('fps', 'integer');
    } else if (id === 'leave_meeting') {
      addField('end_for_all', 'boolean');
    } else if (id === 'moderate_participants') {
      addField('action', 'string', true, [
        'mute_all',
        'set_participant_mic',
        'set_participant_camera',
        'transfer_host',
        'kick_participant',
        'whiteboard_access'
      ]);
      addField('target_user_id', 'string');
      addField('enabled', 'boolean');
      addField('muted', 'boolean');
      addField('allow_self_unmute', 'boolean');
      addField('reason', 'string');
      addField('whiteboard_locked', 'boolean');
      addField('whiteboard_writers_open', 'boolean');
    } else if (id === 'update_client_preferences') {
      addField('enable_microphone_on_join', 'boolean');
      addField('enable_camera_on_join', 'boolean');
      addField('mirror_mode', 'string', false, ['off', 'local_only', 'local_and_remote']);
      addField('camera_video_codec', 'string', false, ['auto', 'h264', 'h265', 'av1']);
      addField('screen_share_resolution', 'string', false, ['1080p', '1440p']);
      addField('screen_share_fps', 'integer');
      addField('all_meetings_e2ee', 'boolean');
      addField('quick_meetings_e2ee', 'boolean');
      addField('theme', 'string', false, ['dark', 'obsidian', 'teal', 'light', 'business_light']);
      addField('audio_route', 'string', false, ['speaker', 'bluetooth', 'earpiece', 'system']);
      addField('keep_screen_on', 'boolean');
      addField('prefer_front_camera', 'boolean');
      addField('share_privacy_shield', 'boolean');
      addField('copilot_auto_captions', 'boolean');
      addField('copilot_translate', 'boolean');
      addField('copilot_auto_minutes', 'boolean');
    } else if (id === 'set_join_media_preferences') {
      addField('enable_microphone_on_join', 'boolean');
      addField('enable_camera_on_join', 'boolean');
      addField('cam_mirror', 'boolean');
      addField('mirror_mode', 'string', false, ['off', 'local_only', 'local_and_remote']);
      addField('prefer_front_camera', 'boolean');
    } else if (id === 'control_app_update') {
      addField('action', 'string', true, ['download', 'install', 'cancel']);
    } else if (id === 'join_or_start_meeting') {
      addField('mode', 'string', true, ['join', 'quick_meeting']);
      addField('meeting_id', 'string');
      addField('password', 'string');
      addField('display_name', 'string');
      addField('title', 'string');
      addField('duration_minutes', 'integer');
      addField('enable_microphone_on_join', 'boolean');
      addField('enable_camera_on_join', 'boolean');
    } else if (id === 'schedule_meeting') {
      addScheduleFields();
      required.push('start_time');
    } else if (id === 'update_scheduled_meeting') {
      addScheduleFields();
      addField('meeting_id', 'string', true);
    } else if (id === 'cancel_scheduled_meeting') {
      addField('meeting_id', 'string', true);
      addField('title', 'string');
    } else if (id === 'manage_contact_group') {
      addField('action', 'string', true, ['create', 'rename', 'reorder', 'delete']);
      addField('name', 'string');
      addField('group_id', 'string');
      addField('current_name', 'string');
      addField('sort_order', 'integer');
    } else if (id === 'update_contact_relation') {
      addField('target_user_id', 'string', true);
      addField('action', 'string', false, ['update', 'remove']);
      addField('is_favorite', 'boolean');
      addField('remark', 'string');
      addField('is_blocked', 'boolean');
      addArrayField('group_ids', 'string');
      addArrayField('group_names', 'string');
      addArrayField('add_group_ids', 'string');
      addArrayField('add_group_names', 'string');
      addArrayField('remove_group_ids', 'string');
      addArrayField('remove_group_names', 'string');
    } else if (id === 'manage_contact_request') {
      addField('action', 'string', true, ['send', 'accept', 'reject']);
      addField('target_user_id', 'string');
      addField('account_or_keyword', 'string');
      addField('greeting', 'string');
      addField('request_id', 'string');
      addField('from_user_id', 'string');
    } else if (id === 'update_my_profile') {
      addField('nickname', 'string');
      addField('email', 'string');
      addField('phone', 'string');
      addField('signature', 'string');
      addField('bio', 'string');
    } else if (id === 'call_contact') {
      addField('target_user_id', 'string', true);
      addField('media_type', 'string', false, ['audio', 'video']);
    }

    const schema: Record<string, Object> = {};
    schema['type'] = 'object';
    schema['properties'] = props;
    schema['required'] = required;
    schema['additionalProperties'] = false;

    const fn: Record<string, Object> = {};
    fn['name'] = meta.id;
    fn['description'] = meta.description;
    fn['parameters'] = schema;

    const wrapper: Record<string, Object> = {};
    wrapper['type'] = 'function';
    wrapper['function'] = fn;
    return wrapper;
  }
}
