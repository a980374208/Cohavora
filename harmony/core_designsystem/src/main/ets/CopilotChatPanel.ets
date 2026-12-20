// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { pasteboard } from '@kit.BasicServicesKit';
import { EffectBackground, EffectScene, EffectState } from './EffectBackground';
import { hilog } from '@kit.PerformanceAnalysisKit';
import {
  AiChatMode,
  AppearanceMode,
  AppLocale,
  AppStrings,
  CohavoraLazyDataSource,
  CopilotContextChipKind,
  CopilotConversationUiState,
  CopilotFollowupEffect,
  CopilotFollowupSubmitMode,
  CopilotFollowupUi,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotPendingActionUi,
  CopilotSessionSummaryUi,
  CopilotSlashCommand,
  CopilotToolStepUi,
  MAX_COPILOT_IMAGES_PER_MESSAGE,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  appendVoiceInputText,
  buildRepeatVirtualScrollOptions,
  copilotContextChipHashTag,
  copilotImageToDataUrl,
  createIdleCopilotConversationState,
  createIdleVoiceInputState
} from 'core_model';
import { CohavoraPalette, CohavoraTheme, paletteForMode } from './CohavoraTheme';
import { CohavoraTestTags } from './CohavoraTestTags';
import { StatusBadgePillV2 } from './CohavoraComponentsV2';
import { StatusBadgeTone } from './CohavoraComponents';
import { CopilotMarkdownText } from './CopilotMarkdownText';

const COPILOT_LOG_DOMAIN: number = 0xD001;
const COPILOT_LOG_TAG: string = 'CohavoraCopilot';

function logCopilotUiWarn(op: string, err?: Object | string): void {
  let detail: string = 'unknown';
  if (typeof err === 'string') {
    detail = 'string';
  } else if (err instanceof Error) {
    detail = err.name.length > 0 ? err.name.slice(0, 48) : 'Error';
  } else if (err !== undefined) {
    detail = 'object';
  }
  hilog.warn(COPILOT_LOG_DOMAIN, COPILOT_LOG_TAG, '%{public}s failed (%{public}s)', op, detail);
}

function copilotTr(key: string, langCode: string): string {
  if (langCode === '') {
    return AppStrings.get(key);
  }
  switch (key) {
    case 'default_title_meeting':
      return AppStrings.get('copilot_default_title_meeting');
    case 'default_title_lobby':
      return AppStrings.get('copilot_default_title_lobby');
    case 'status_paused':
      return AppStrings.get('copilot_status_paused');
    case 'status_configured':
      return AppStrings.get('copilot_status_configured');
    case 'status_unconfigured':
      return AppStrings.get('copilot_status_unconfigured');
    case 'mode_agent':
      return AppStrings.get('copilot_mode_agent');
    case 'mode_ask':
      return AppStrings.get('copilot_mode_ask');
    case 'history_btn':
      return AppStrings.get('copilot_history_btn');
    case 'new_chat_btn':
      return AppStrings.get('copilot_new_chat_btn');
    case 'settings_btn':
      return AppStrings.get('copilot_settings_btn');
    case 'close_btn':
      return AppStrings.get('copilot_close_btn');
    case 'export_btn':
      return AppStrings.get('copilot_export_btn');
    case 'clear_btn':
      return AppStrings.get('copilot_clear_btn');
    case 'not_configured_title':
      return AppStrings.get('copilot_not_configured_title');
    case 'not_configured_desc':
      return AppStrings.get('copilot_not_configured_desc');
    case 'go_settings_btn':
      return AppStrings.get('copilot_go_settings_btn');
    case 'e2ee_title':
      return AppStrings.get('copilot_e2ee_title');
    case 'e2ee_desc_blocked':
      return AppStrings.get('copilot_e2ee_desc_blocked');
    case 'e2ee_desc_authorized':
      return AppStrings.get('copilot_e2ee_desc_authorized');
    case 'e2ee_auth_btn':
      return AppStrings.get('copilot_e2ee_auth_btn');
    case 'e2ee_revoke_btn':
      return AppStrings.get('copilot_e2ee_revoke_btn');
    case 'history_title':
      return AppStrings.get('copilot_history_title');
    case 'history_back':
      return AppStrings.get('copilot_history_back');
    case 'history_empty':
      return AppStrings.get('copilot_history_empty');
    case 'untitled_session':
      return AppStrings.get('copilot_untitled_session');
    case 'session_msgs_fmt':
      return AppStrings.get('copilot_session_msgs_fmt');
    case 'rename_title':
      return AppStrings.get('copilot_rename_title');
    case 'rename_placeholder':
      return AppStrings.get('copilot_rename_placeholder');
    case 'rename_btn':
      return AppStrings.get('copilot_rename_btn');
    case 'delete_btn':
      return AppStrings.get('copilot_delete_btn');
    case 'confirm_btn':
      return AppStrings.get('action_confirm');
    case 'cancel_btn':
      return AppStrings.get('action_cancel');
    case 'empty_in_meeting_title':
      return AppStrings.get('copilot_empty_in_meeting_title');
    case 'empty_in_meeting_desc':
      return AppStrings.get('copilot_empty_in_meeting_desc');
    case 'empty_lobby_title':
      return AppStrings.get('copilot_empty_lobby_title');
    case 'empty_lobby_desc':
      return AppStrings.get('copilot_empty_lobby_desc');
    case 'sender_me':
      return AppStrings.get('copilot_sender_me');
    case 'sender_assistant':
      return AppStrings.get('copilot_sender_assistant');
    case 'sender_error':
      return AppStrings.get('copilot_sender_error');
    case 'streaming_badge':
      return AppStrings.get('copilot_streaming_badge');
    case 'canceled_badge':
      return AppStrings.get('copilot_canceled_badge');
    case 'thinking_title':
      return AppStrings.get('copilot_thinking_title');
    case 'thinking_duration_fmt':
      return AppStrings.get('copilot_thinking_duration_fmt');
    case 'tool_running':
      return AppStrings.get('copilot_tool_running');
    case 'tool_pending':
      return AppStrings.get('copilot_tool_pending');
    case 'tool_done':
      return AppStrings.get('copilot_tool_done');
    case 'tool_rejected':
      return AppStrings.get('copilot_tool_rejected');
    case 'tool_failed':
      return AppStrings.get('copilot_tool_failed');
    case 'pending_title':
      return AppStrings.get('copilot_pending_title');
    case 'action_status_pending':
      return AppStrings.get('copilot_action_status_pending');
    case 'action_status_confirmed':
      return AppStrings.get('copilot_action_status_confirmed');
    case 'action_status_executed':
      return AppStrings.get('copilot_action_status_executed');
    case 'action_status_rejected':
      return AppStrings.get('copilot_action_status_rejected');
    case 'action_status_failed':
      return AppStrings.get('copilot_action_status_failed');
    case 'approve_btn':
      return AppStrings.get('copilot_approve_btn');
    case 'reject_btn':
      return AppStrings.get('copilot_reject_btn');
    case 'copy_btn':
      return AppStrings.get('copilot_copy_btn');
    case 'copied_btn':
      return AppStrings.get('copilot_copied_btn');
    case 'regenerate_btn':
      return AppStrings.get('copilot_regenerate_btn');
    case 'retry_btn':
      return AppStrings.get('copilot_retry_btn');
    case 'edit_resend_btn':
      return AppStrings.get('copilot_edit_resend_btn');
    case 'editing_banner':
      return AppStrings.get('copilot_editing_banner');
    case 'processing_hint':
      return AppStrings.get('copilot_processing_hint');
    case 'context_btn':
      return AppStrings.get('copilot_context_btn');
    case 'slash_title':
      return AppStrings.get('copilot_slash_title');
    case 'input_placeholder':
      return AppStrings.get('copilot_input_placeholder');
    case 'send_btn':
      return AppStrings.get('copilot_send_btn');
    case 'stop_btn':
      return AppStrings.get('copilot_stop_btn');
    default:
      return key;
  }
}

function copilotTrFormat(key: string, langCode: string, arg: string | number): string {
  if (langCode === '') {
    return AppStrings.format(key, arg);
  }
  return AppStrings.format(key, arg);
}

function chipLabel(kind: CopilotContextChipKind, langCode: string): string {
  if (langCode === '') {
    return AppStrings.get('copilot_chip_default');
  }
  switch (kind) {
    case CopilotContextChipKind.MEETING_CHAT:
      return AppStrings.get('copilot_chip_meeting_chat');
    case CopilotContextChipKind.TRANSCRIPT:
      return AppStrings.get('copilot_chip_transcript');
    case CopilotContextChipKind.TELEMETRY:
      return AppStrings.get('copilot_chip_telemetry');
    case CopilotContextChipKind.PARTICIPANTS:
      return AppStrings.get('copilot_chip_participants');
    case CopilotContextChipKind.SCHEDULE:
      return AppStrings.get('copilot_chip_schedule');
    default:
      return AppStrings.get('copilot_chip_default');
  }
}

function createPlaceholderMessage(): CopilotMessageUi {
  return {
    id: '',
    role: 'assistant',
    content: '',
    createdAtMs: 0
  };
}

function createPlaceholderSessionSummary(): CopilotSessionSummaryUi {
  return {
    id: '',
    title: '',
    updatedAtMs: 0,
    messageCount: 0
  };
}

function collectPendingActions(msg: CopilotMessageUi): Array<CopilotPendingActionUi> {
  const out: Array<CopilotPendingActionUi> = [];
  const seen: Set<string> = new Set<string>();
  if (msg.pendingActions !== undefined) {
    for (let i: number = 0; i < msg.pendingActions.length; i++) {
      const act: CopilotPendingActionUi = msg.pendingActions[i];
      if (!seen.has(act.id)) {
        seen.add(act.id);
        out.push(act);
      }
    }
  }
  return out;
}

function buildMessageKey(msg: CopilotMessageUi): string {
  return msg.id;
}

function sameCopilotPanelMessage(a: CopilotMessageUi, b: CopilotMessageUi): boolean {
  if (a === b) return true;
  if (a.id !== b.id || a.role !== b.role || a.content !== b.content || a.createdAtMs !== b.createdAtMs ||
    a.thinking !== b.thinking || a.thinkingDurationMs !== b.thinkingDurationMs ||
    a.streaming !== b.streaming || a.canceled !== b.canceled || a.errorText !== b.errorText) return false;

  const stepsA = a.toolSteps ?? [];
  const stepsB = b.toolSteps ?? [];
  if (stepsA.length !== stepsB.length) return false;
  for (let i = 0; i < stepsA.length; i++) {
    const x = stepsA[i];
    const y = stepsB[i];
    if (x.id !== y.id || x.toolId !== y.toolId || x.label !== y.label ||
      x.status !== y.status || x.summary !== y.summary || x.pendingId !== y.pendingId) return false;
  }
  const actionsA = collectPendingActions(a);
  const actionsB = collectPendingActions(b);
  if (actionsA.length !== actionsB.length) return false;
  for (let i = 0; i < actionsA.length; i++) {
    const x = actionsA[i];
    const y = actionsB[i];
    if (x.id !== y.id || x.toolId !== y.toolId || x.status !== y.status || x.preview !== y.preview ||
      x.resultText !== y.resultText || x.callId !== y.callId || x.inMeeting !== y.inMeeting) return false;
  }
  const imagesA = a.images ?? [];
  const imagesB = b.images ?? [];
  if (imagesA.length !== imagesB.length) return false;
  for (let i = 0; i < imagesA.length; i++) {
    const x = imagesA[i];
    const y = imagesB[i];
    if (x.id !== y.id || x.fileName !== y.fileName || x.mimeType !== y.mimeType || x.width !== y.width ||
      x.height !== y.height || x.originalSizeBytes !== y.originalSizeBytes || x.base64Data !== y.base64Data) return false;
  }
  const followupsA = a.followups ?? [];
  const followupsB = b.followups ?? [];
  if (followupsA.length !== followupsB.length) return false;
  for (let i = 0; i < followupsA.length; i++) {
    const x = followupsA[i];
    const y = followupsB[i];
    if (x.label !== y.label || x.prompt !== y.prompt || x.primary !== y.primary) return false;
  }
  const chipsA = a.contextChips ?? [];
  const chipsB = b.contextChips ?? [];
  return chipsA.length === chipsB.length && chipsA.every((chip: CopilotContextChipKind, i: number) => chip === chipsB[i]);
}

function sessionKey(s: CopilotSessionSummaryUi): string {
  return s.id;
}

function sameSessionSummary(a: CopilotSessionSummaryUi, b: CopilotSessionSummaryUi): boolean {
  return a.id === b.id &&
    a.title === b.title &&
    a.updatedAtMs === b.updatedAtMs &&
    a.messageCount === b.messageCount;
}

function areSessionSummariesEqual(
  prev: Array<CopilotSessionSummaryUi>,
  next: Array<CopilotSessionSummaryUi>
): boolean {
  if (prev === next) {
    return true;
  }
  if (prev.length !== next.length) {
    return false;
  }
  for (let i: number = 0; i < prev.length; i++) {
    if (!sameSessionSummary(prev[i], next[i])) {
      return false;
    }
  }
  return true;
}

function writeTextToClipboard(text: string): void {
  if (text.length === 0) {
    return;
  }
  try {
    const data: pasteboard.PasteData = pasteboard.createData(
      pasteboard.MIMETYPE_TEXT_PLAIN,
      text
    );
    pasteboard.getSystemPasteboard().setData(data).catch((err: Object) => {
      logCopilotUiWarn('writeTextToClipboard.setData', err);
    });
  } catch (err) {
    logCopilotUiWarn('writeTextToClipboard.createData', err as Object);
  }
}

@ReusableV2
@ComponentV2
struct CopilotHistorySessionDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = 'zh';
  @Param session: CopilotSessionSummaryUi = createPlaceholderSessionSummary();
  @Param isActive: boolean = false;
  @Param busy: boolean = false;
  @Event onSwitch: (sessionId: string) => void = (_id: string) => {};
  @Event onRequestRename: (session: CopilotSessionSummaryUi) => void = (_s: CopilotSessionSummaryUi) => {};
  @Event onDelete: (sessionId: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Column({ space: 3 }) {
        Text(
          this.session.title.trim().length > 0
            ? this.session.title
            : copilotTr('untitled_session', this.appLangCode)
        )
          .fontSize(13.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.isActive ? this.palette().accent : this.palette().text)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .width('100%')

        Row({ space: 8 }) {
          Text(copilotTrFormat('copilot_session_msgs_fmt', this.appLangCode, this.session.messageCount))
            .fontSize(11)
            .fontColor(this.palette().textSub)

          if (this.session.updatedAtMs > 0) {
            Text(AppLocale.formatMonthDayTime(this.session.updatedAtMs))
              .fontSize(11)
              .fontColor(this.palette().textMuted)
          }
        }
        .width('100%')
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Row({ space: 6 }) {
        Button(copilotTr('rename_btn', this.appLangCode))
          .height(28)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.busy ? this.palette().textMuted : this.palette().textSub)
          .backgroundColor(this.palette().surface)
          .border({ width: 1, color: this.palette().border })
          .enabled(!this.busy)
          .onClick(() => {
            this.onRequestRename(this.session);
          })

        Button(copilotTr('delete_btn', this.appLangCode))
          .height(28)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.busy ? this.palette().textMuted : this.palette().danger)
          .backgroundColor(this.palette().dangerSoft)
          .enabled(!this.busy)
          .onClick(() => {
            this.onDelete(this.session.id);
          })
      }
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(14)
    .backgroundColor(this.isActive ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.isActive ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onSwitch(this.session.id);
    })
  }
}

@ComponentV2
struct CopilotStreamingBadge {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param label: string = '';

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 5 }) {
      Column()
        .width(7)
        .height(7)
        .borderRadius(3.5)
        .backgroundColor(this.palette().accent)
        .accessibilityLevel('no')
      Text(this.label)
        .fontSize(10.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.palette().accent)
    }
    .padding({ left: 7, right: 7, top: 2, bottom: 2 })
    .borderRadius(999)
    .backgroundColor(this.palette().accentSoft)
    .alignItems(VerticalAlign.Center)
  }
}

@ComponentV2
struct CopilotVoiceStatusBar {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param voiceInputState: VoiceInputUiState = createIdleVoiceInputState();
  @Param expectedTarget: VoiceInputTarget = VoiceInputTarget.LOBBY;

  @Event onOpenVoiceSettings: () => void = () => {};
  @Event onClearError: () => void = () => {};
  @Event onCancel: () => void = () => {};
  @Event onFinish: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private isVoiceActive(): boolean {
    return this.voiceInputState.target === this.expectedTarget;
  }

  private isListening(): boolean {
    return this.isVoiceActive() && this.voiceInputState.phase === VoiceInputPhase.LISTENING;
  }

  private isTranscribing(): boolean {
    return this.isVoiceActive() && this.voiceInputState.phase === VoiceInputPhase.TRANSCRIBING;
  }

  private voiceErrorText(): string {
    if (!this.isVoiceActive()) {
      return '';
    }
    return this.voiceInputState.errorMessage.trim();
  }

  private listeningLabel(): string {
    const backend: string = this.voiceInputState.backendLabel.trim();
    if (backend.length > 0) {
      return backend;
    }
    return AppStrings.get('copilot_voice_listening');
  }

  private audioProgressPercent(): number {
    const clamped: number = Math.min(1.0, Math.max(0.06, this.voiceInputState.audioLevel));
    return Math.round(clamped * 100);
  }

  build() {
    if (this.voiceErrorText().length > 0 || this.isTranscribing() || this.isListening()) {
      Column({ space: 6 }) {
        if (this.voiceErrorText().length > 0) {
          Row({ space: 6 }) {
            Text(this.voiceErrorText())
              .fontSize(12)
              .lineHeight(17)
              .fontColor(this.palette().danger)
              .layoutWeight(1)

            Button(AppStrings.get('copilot_voice_settings_btn'))
              .id(CohavoraTestTags.COPILOT_VOICE_SETTINGS_BTN)
              .height(28)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().surface)
              .border({ width: 1, color: this.palette().accent })
              .onClick(() => {
                this.onOpenVoiceSettings();
              })

            Button(AppStrings.get('action_close'))
              .height(28)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surface)
              .border({ width: 1, color: this.palette().border })
              .onClick(() => {
                this.onClearError();
              })
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)
        } else if (this.isTranscribing()) {
          Row({ space: 8 }) {
            LoadingProgress()
              .width(16)
              .height(16)
              .color(this.palette().accent)
              .accessibilityLevel('no')

            Text(AppStrings.get('copilot_voice_transcribing'))
              .fontSize(12)
              .fontColor(this.palette().text)
              .layoutWeight(1)

            Button(AppStrings.get('action_cancel'))
              .height(28)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surface)
              .border({ width: 1, color: this.palette().border })
              .onClick(() => {
                this.onCancel();
              })
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)
        } else {
          Row({ space: 8 }) {
            Column()
              .width(8)
              .height(8)
              .borderRadius(4)
              .backgroundColor(this.palette().danger)
              .accessibilityLevel('no')

            Text(this.listeningLabel())
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .layoutWeight(1)

            Button(AppStrings.get('action_cancel'))
              .height(28)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surface)
              .border({ width: 1, color: this.palette().border })
              .onClick(() => {
                this.onCancel();
              })

            Button(AppStrings.get('copilot_voice_finish'))
              .height(28)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().onAccent)
              .backgroundColor(this.palette().accent)
              .onClick(() => {
                this.onFinish();
              })
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          Progress({
            value: this.audioProgressPercent(),
            total: 100,
            type: ProgressType.Linear
          })
            .width('100%')
            .height(4)
            .color(this.palette().accent)
            .backgroundColor(this.palette().surface)

          if (this.voiceInputState.partialText.trim().length > 0) {
            Text(this.voiceInputState.partialText)
              .fontSize(12)
              .lineHeight(17)
              .fontColor(this.palette().textSub)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .width('100%')
          }
        }
      }
      .id(CohavoraTestTags.COPILOT_VOICE_STATUS_BAR)
      .width('100%')
      .padding({ left: 12, right: 12, top: 9, bottom: 9 })
      .borderRadius(12)
      .backgroundColor(
        this.voiceErrorText().length > 0 ? this.palette().dangerSoft : this.palette().surfaceAlt
      )
      .border({
        width: 1,
        color: this.voiceErrorText().length > 0 ? this.palette().danger : this.palette().accent
      })
    }
  }
}

@ReusableV2
@ComponentV2
export struct CopilotPanelMessageDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = 'zh';
  @Param message: CopilotMessageUi = createPlaceholderMessage();
  @Param thinkingExpanded: boolean = false;
  @Param canInteract: boolean = true;
  @Param canRetryLastTurn: boolean = false;
  @Param showFollowups: boolean = false;
  @Param dimFollowups: boolean = false;

  @Event onToggleThinking: (messageId: string) => void = (_id: string) => {};
  @Event onConfirmAction: (actionId: string) => void = (_id: string) => {};
  @Event onRejectAction: (actionId: string) => void = (_id: string) => {};
  @Event onRegenerate: (messageId: string) => void = (_id: string) => {};
  @Event onRetryLastTurn: () => void = () => {};
  @Event onEditAndResend: (msg: CopilotMessageUi) => void = (_m: CopilotMessageUi) => {};
  @Event onSelectFollowup: (followup: CopilotFollowupUi) => void = (_f: CopilotFollowupUi) => {};

  @Local private copied: boolean = false;
  private copyTimerId: number = -1;

  aboutToDisappear(): void {
    this.clearCopyTimer();
  }

  aboutToReuse(): void {
    this.clearCopyTimer();
    this.copied = false;
  }

  @Monitor('message')
  onMessageChanged(): void {
    this.clearCopyTimer();
    this.copied = false;
  }

  private clearCopyTimer(): void {
    if (this.copyTimerId >= 0) {
      clearTimeout(this.copyTimerId);
      this.copyTimerId = -1;
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private handleCopyMessage(): void {
    writeTextToClipboard(this.message.content);
    this.clearCopyTimer();
    this.copied = true;
    this.copyTimerId = setTimeout(() => {
      this.copyTimerId = -1;
      this.copied = false;
    }, 1600);
  }

  private thinkingTitle(): string {
    const durMs: number = this.message.thinkingDurationMs !== undefined ? this.message.thinkingDurationMs : 0;
    if (durMs > 0) {
      const secText: string = (durMs / 1000.0).toFixed(1);
      return copilotTrFormat('copilot_thinking_duration_fmt', this.appLangCode, secText);
    }
    return copilotTr('thinking_title', this.appLangCode);
  }

  private stepStatusLabel(status: string): string {
    if (status === 'running') {
      return copilotTr('tool_running', this.appLangCode);
    }
    if (status === 'pending') {
      return copilotTr('tool_pending', this.appLangCode);
    }
    if (status === 'done') {
      return copilotTr('tool_done', this.appLangCode);
    }
    if (status === 'rejected') {
      return copilotTr('tool_rejected', this.appLangCode);
    }
    return copilotTr('tool_failed', this.appLangCode);
  }

  private stepStatusTone(status: string): StatusBadgeTone {
    if (status === 'running') {
      return StatusBadgeTone.ACCENT;
    }
    if (status === 'pending') {
      return StatusBadgeTone.WARNING;
    }
    if (status === 'done') {
      return StatusBadgeTone.SUCCESS;
    }
    if (status === 'failed') {
      return StatusBadgeTone.DANGER;
    }
    return StatusBadgeTone.NEUTRAL;
  }

  private stepStatusSymbol(status: string): string {
    if (status === 'pending') {
      return '!';
    }
    if (status === 'done') {
      return '✓';
    }
    if (status === 'rejected') {
      return '⊘';
    }
    return '✕';
  }

  private stepStatusColor(status: string): string {
    if (status === 'running') {
      return this.palette().accent;
    }
    if (status === 'pending') {
      return this.palette().warning;
    }
    if (status === 'done') {
      return this.palette().success;
    }
    if (status === 'rejected') {
      return this.palette().textMuted;
    }
    return this.palette().danger;
  }

  private stepStatusBgColor(status: string): string {
    if (status === 'pending') {
      return this.palette().warningSoft;
    }
    if (status === 'done') {
      return this.palette().successSoft;
    }
    if (status === 'rejected') {
      return this.palette().surfaceAlt;
    }
    return this.palette().dangerSoft;
  }

  private actionStatusLabel(status: string): string {
    if (status === 'confirmed') {
      return copilotTr('action_status_confirmed', this.appLangCode);
    }
    if (status === 'executed') {
      return copilotTr('action_status_executed', this.appLangCode);
    }
    if (status === 'rejected') {
      return copilotTr('action_status_rejected', this.appLangCode);
    }
    if (status === 'failed') {
      return copilotTr('action_status_failed', this.appLangCode);
    }
    return copilotTr('action_status_pending', this.appLangCode);
  }

  private actionStatusTone(status: string): StatusBadgeTone {
    if (status === 'executed' || status === 'confirmed') {
      return StatusBadgeTone.SUCCESS;
    }
    if (status === 'rejected' || status === 'failed') {
      return StatusBadgeTone.DANGER;
    }
    return StatusBadgeTone.WARNING;
  }

  build() {
    if (this.message.role === 'user') {
      Row() {
        Blank()
        Column({ space: 6 }) {
          Text(copilotTr('sender_me', this.appLangCode))
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().accent)
            .width('100%')

          if (this.message.images !== undefined && this.message.images.length > 0) {
            Scroll() {
              Row({ space: 6 }) {
                Repeat<CopilotImageAttachment>(this.message.images)
                  .each((ri: RepeatItem<CopilotImageAttachment>) => {
                    if (ri.item.base64Data.trim().length > 0) {
                      Image(copilotImageToDataUrl(ri.item))
                        .width(64)
                        .height(64)
                        .borderRadius(10)
                        .objectFit(ImageFit.Cover)
                        .autoResize(true)
                        .backgroundColor(this.palette().surface)
                        .border({ width: 1, color: this.palette().border })
                    } else {
                      Column({ space: 3 }) {
                        Text(ri.item.fileName.trim().length > 0 ? ri.item.fileName : 'image')
                          .fontSize(10.5)
                          .fontWeight(FontWeight.Medium)
                          .fontColor(this.palette().textSub)
                          .maxLines(1)
                          .textOverflow({ overflow: TextOverflow.Ellipsis })
                          .width('100%')

                        Text(AppStrings.get('copilot_image_history_omitted'))
                          .fontSize(9.5)
                          .lineHeight(13)
                          .fontColor(this.palette().textMuted)
                          .maxLines(2)
                          .textOverflow({ overflow: TextOverflow.Ellipsis })
                          .width('100%')
                      }
                      .constraintSize({ minWidth: 100, maxWidth: 168 })
                      .height(64)
                      .padding({ left: 8, right: 8, top: 6, bottom: 6 })
                      .borderRadius(10)
                      .backgroundColor(this.palette().isDark ? '#FF252D3B' : '#FFE8EDF2')
                      .border({ width: 1, color: this.palette().border })
                      .justifyContent(FlexAlign.Center)
                      .alignItems(HorizontalAlign.Start)
                    }
                  })
                  .key((img: CopilotImageAttachment, idx: number) =>
                    `${idx}_${img.id}_${img.base64Data.length > 0 ? 1 : 0}`
                  )
              }
            }
            .scrollable(ScrollDirection.Horizontal)
            .scrollBar(BarState.Off)
            .width('100%')
          }

          if (this.message.contextChips !== undefined && this.message.contextChips.length > 0) {
            Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
              Repeat<CopilotContextChipKind>(this.message.contextChips)
                .each((ri: RepeatItem<CopilotContextChipKind>) => {
                  Text(copilotContextChipHashTag(ri.item))
                    .fontSize(10.5)
                    .fontFamily('monospace')
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().accent)
                    .padding({ left: 7, right: 7, top: 2, bottom: 2 })
                    .margin({ right: 5, bottom: 4 })
                    .borderRadius(999)
                    .backgroundColor(this.palette().surface)
                    .border({ width: 1, color: this.palette().accent })
                })
                .key((chip: CopilotContextChipKind, idx: number) => `${idx}_${chip}`)
            }
            .width('100%')
          }

          if (this.message.content.length > 0) {
            Text(this.message.content)
              .fontSize(13)
              .lineHeight(19)
              .fontColor(this.palette().text)
              .copyOption(CopyOptions.LocalDevice)
              .width('100%')
          }

          Row({ space: 10 }) {
            Blank()
            if (this.message.content.trim().length > 0) {
              Text(
                this.copied
                  ? copilotTr('copied_btn', this.appLangCode)
                  : copilotTr('copy_btn', this.appLangCode)
              )
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.copied ? this.palette().success : this.palette().textSub)
                .padding({ left: 4, right: 4, top: 2, bottom: 2 })
                .onClick(() => {
                  this.handleCopyMessage();
                })
            }
            Text(copilotTr('edit_resend_btn', this.appLangCode))
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.canInteract ? this.palette().accent : this.palette().textMuted)
              .padding({ left: 4, right: 4, top: 2, bottom: 2 })
              .onClick(() => {
                if (this.canInteract) {
                  this.onEditAndResend(this.message);
                }
              })
          }
          .width('100%')
        }
        .width('90%')
        .padding({ left: 12, right: 12, top: 10, bottom: 10 })
        .borderRadius(14)
        .backgroundColor(this.palette().accentSoft)
        .border({ width: 1, color: this.palette().accent })
      }
      .width('100%')
    } else {
      Row() {
        Column({ space: 8 }) {
          Row({ space: 6 }) {
            Text(
              this.message.role === 'error'
                ? copilotTr('sender_error', this.appLangCode)
                : copilotTr('sender_assistant', this.appLangCode)
            )
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.message.role === 'error' ? this.palette().danger : this.palette().accent)

            Blank()

            if (this.message.streaming === true) {
              CopilotStreamingBadge({
                themeMode: this.themeMode,
                label: copilotTr('streaming_badge', this.appLangCode)
              })
            } else if (this.message.canceled === true) {
              Text(copilotTr('canceled_badge', this.appLangCode))
                .fontSize(10.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().textMuted)
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          if (this.message.thinking !== undefined && this.message.thinking.trim().length > 0) {
            Column({ space: 0 }) {
              Row({ space: 6 }) {
                Text(this.thinkingTitle())
                  .fontSize(11.5)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(this.palette().textSub)
                  .layoutWeight(1)

                Text(this.thinkingExpanded ? '▾' : '▸')
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                  .accessibilityLevel('no')
              }
              .width('100%')
              .padding({ left: 10, right: 10, top: 7, bottom: 7 })
              .onClick(() => {
                this.onToggleThinking(this.message.id);
              })

              if (this.thinkingExpanded) {
                Divider().color(this.palette().border)
                Text(this.message.thinking)
                  .fontSize(11.5)
                  .lineHeight(17)
                  .fontColor(this.palette().textSub)
                  .copyOption(CopyOptions.LocalDevice)
                  .width('100%')
                  .padding({ left: 10, right: 10, top: 8, bottom: 8 })
              }
            }
            .width('100%')
            .borderRadius(10)
            .backgroundColor(this.palette().surface)
            .border({ width: 1, color: this.palette().border })
          }

          if (this.message.toolSteps !== undefined && this.message.toolSteps.length > 0) {
            Column({ space: 6 }) {
              Repeat<CopilotToolStepUi>(this.message.toolSteps)
                .each((ri: RepeatItem<CopilotToolStepUi>) => {
                  Column({ space: 3 }) {
                    Row({ space: 6 }) {
                      if (ri.item.status === 'running') {
                        LoadingProgress()
                          .width(14)
                          .height(14)
                          .color(this.palette().accent)
                          .accessibilityLevel('no')
                      } else {
                        Column() {
                          Text(this.stepStatusSymbol(ri.item.status))
                            .fontSize(10)
                            .fontWeight(FontWeight.Bold)
                            .fontColor(this.stepStatusColor(ri.item.status))
                        }
                        .width(16)
                        .height(16)
                        .borderRadius(8)
                        .backgroundColor(this.stepStatusBgColor(ri.item.status))
                        .justifyContent(FlexAlign.Center)
                        .alignItems(HorizontalAlign.Center)
                        .accessibilityLevel('no')
                      }
                      Text(ri.item.label.trim().length > 0 ? ri.item.label : ri.item.toolId)
                        .fontSize(12)
                        .fontWeight(FontWeight.Medium)
                        .fontColor(this.palette().text)
                        .maxLines(1)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                        .layoutWeight(1)

                      StatusBadgePillV2({
                        themeMode: this.themeMode,
                        text: this.stepStatusLabel(ri.item.status),
                        tone: this.stepStatusTone(ri.item.status)
                      })
                    }
                    .width('100%')
                    .alignItems(VerticalAlign.Center)

                    if (ri.item.summary.trim().length > 0) {
                      Text(ri.item.summary)
                        .fontSize(11)
                        .lineHeight(15)
                        .fontColor(this.palette().textSub)
                        .maxLines(2)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                        .width('100%')
                    }
                  }
                  .width('100%')
                })
                .key((step: CopilotToolStepUi) => `${step.id}_${step.status}_${step.summary.length}`)
            }
            .width('100%')
            .padding({ left: 10, right: 10, top: 8, bottom: 8 })
            .borderRadius(10)
            .backgroundColor(this.palette().surface)
            .border({ width: 1, color: this.palette().border })
          }

          if (this.message.content.trim().length > 0) {
            CopilotMarkdownText({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              markdown: this.message.content,
              textColor: this.message.role === 'error' ? this.palette().danger : this.palette().text,
              baseFontSize: 13,
              baseLineHeight: 19
            })
          } else if (
            this.message.streaming === true &&
            (this.message.thinking === undefined || this.message.thinking.trim().length === 0) &&
            (this.message.toolSteps === undefined || this.message.toolSteps.length === 0)
          ) {
            Text(copilotTr('processing_hint', this.appLangCode))
              .fontSize(12.5)
              .fontColor(this.palette().textSub)
              .width('100%')
          }

          if (
            this.message.errorText !== undefined &&
            this.message.errorText.trim().length > 0 &&
            this.message.errorText.trim() !== this.message.content.trim()
          ) {
            Text(this.message.errorText)
              .fontSize(12)
              .lineHeight(17)
              .fontColor(this.palette().danger)
              .width('100%')
          }

          if (collectPendingActions(this.message).length > 0) {
            Column({ space: 8 }) {
              Repeat<CopilotPendingActionUi>(collectPendingActions(this.message))
                .each((ri: RepeatItem<CopilotPendingActionUi>) => {
                  Column({ space: 8 }) {
                    Row({ space: 6 }) {
                      StatusBadgePillV2({
                        themeMode: this.themeMode,
                        text: this.actionStatusLabel(ri.item.status),
                        tone: this.actionStatusTone(ri.item.status)
                      })
                      Text(copilotTr('pending_title', this.appLangCode))
                        .fontSize(11.5)
                        .fontWeight(FontWeight.Bold)
                        .fontColor(
                          ri.item.status === 'pending'
                            ? this.palette().warning
                            : this.palette().textSub
                        )
                        .layoutWeight(1)
                    }
                    .width('100%')
                    .alignItems(VerticalAlign.Center)

                    Text(ri.item.preview)
                      .fontSize(12.5)
                      .lineHeight(18)
                      .fontWeight(FontWeight.Medium)
                      .fontColor(this.palette().text)
                      .width('100%')

                    if (ri.item.status === 'pending') {
                      Row({ space: 8 }) {
                        Button(copilotTr('reject_btn', this.appLangCode))
                          .layoutWeight(1)
                          .height(34)
                          .borderRadius(999)
                          .fontSize(12)
                          .fontWeight(FontWeight.Medium)
                          .fontColor(this.palette().text)
                          .backgroundColor(this.palette().surface)
                          .border({ width: 1, color: this.palette().border })
                          .onClick(() => {
                            this.onRejectAction(ri.item.id);
                          })

                        Button(copilotTr('approve_btn', this.appLangCode))
                          .layoutWeight(1)
                          .height(34)
                          .borderRadius(999)
                          .fontSize(12)
                          .fontWeight(FontWeight.Bold)
                          .fontColor(this.palette().onAccent)
                          .backgroundColor(this.palette().accent)
                          .onClick(() => {
                            this.onConfirmAction(ri.item.id);
                          })
                      }
                      .width('100%')
                    } else if (ri.item.resultText.trim().length > 0) {
                      Text(ri.item.resultText)
                        .fontSize(11.5)
                        .lineHeight(16)
                        .fontColor(this.palette().textSub)
                        .width('100%')
                    }
                  }
                  .width('100%')
                  .padding(10)
                  .borderRadius(12)
                  .backgroundColor(this.palette().surfaceTonal)
                  .border({
                    width: 1,
                    color: ri.item.status === 'pending'
                      ? this.palette().warning
                      : this.palette().border
                  })
                })
                .key((act: CopilotPendingActionUi) => `${act.id}_${act.status}_${act.resultText.length}`)
            }
            .width('100%')
          }

          if (this.message.streaming !== true) {
            Row({ space: 12 }) {
              if (this.message.content.trim().length > 0) {
                Text(
                  this.copied
                    ? copilotTr('copied_btn', this.appLangCode)
                    : copilotTr('copy_btn', this.appLangCode)
                )
                  .fontSize(11)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(this.copied ? this.palette().success : this.palette().textSub)
                  .padding({ top: 2, bottom: 2 })
                  .onClick(() => {
                    this.handleCopyMessage();
                  })
              }

              Text(copilotTr('regenerate_btn', this.appLangCode))
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.canInteract ? this.palette().textSub : this.palette().textMuted)
                .padding({ top: 2, bottom: 2 })
                .onClick(() => {
                  if (this.canInteract) {
                    this.onRegenerate(this.message.id);
                  }
                })

              if (this.message.role === 'error' && this.canRetryLastTurn) {
                Text(copilotTr('retry_btn', this.appLangCode))
                  .fontSize(11)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.canInteract ? this.palette().accent : this.palette().textMuted)
                  .padding({ top: 2, bottom: 2 })
                  .onClick(() => {
                    if (this.canInteract) {
                      this.onRetryLastTurn();
                    }
                  })
              }
            }
            .width('100%')
          }

          if (
            this.showFollowups &&
            this.message.streaming !== true &&
            this.message.followups !== undefined &&
            this.message.followups.length > 0
          ) {
            Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
              Repeat<CopilotFollowupUi>(this.message.followups)
                .each((ri: RepeatItem<CopilotFollowupUi>) => {
                  Button(
                    (ri.item.primary === true || ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE)
                      ? `✓ ${ri.item.label}`
                      : (ri.item.submitMode === CopilotFollowupSubmitMode.PREFILL
                        ? `✎ ${ri.item.label}`
                        : `${ri.item.label} ›`)
                  )
                    .id(
                      (ri.item.primary === true || ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE)
                        ? CohavoraTestTags.COPILOT_CONFIRM_FOLLOWUP_CHIP
                        : undefined
                    )
                    .height(30)
                    .borderRadius(999)
                    .padding({ left: 11, right: 11 })
                    .margin({ right: 6, bottom: 6 })
                    .fontSize(11.5)
                    .fontWeight(
                      (ri.item.primary === true ||
                        ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE ||
                        ri.item.effect === CopilotFollowupEffect.WRITE_PROPOSAL)
                        ? FontWeight.Bold
                        : FontWeight.Medium
                    )
                    .fontColor(
                      (ri.item.primary === true || ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE)
                        ? (this.canInteract ? this.palette().onAccent : this.palette().textMuted)
                        : ((this.canInteract && !this.dimFollowups) ? this.palette().accent : this.palette().textMuted)
                    )
                    .backgroundColor(
                      (ri.item.primary === true || ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE)
                        ? (this.canInteract ? this.palette().accent : this.palette().surfaceAlt)
                        : (this.dimFollowups ? this.palette().surfaceAlt : this.palette().surface)
                    )
                    .border(
                      (ri.item.primary === true || ri.item.effect === CopilotFollowupEffect.CONFIRM_CONTINUE)
                        ? { width: 0 }
                        : {
                            width: ri.item.effect === CopilotFollowupEffect.WRITE_PROPOSAL ? 1.5 : 1,
                            color: this.dimFollowups ? this.palette().border : this.palette().accent
                          }
                    )
                    .enabled(this.canInteract)
                    .onClick(() => {
                      if (this.canInteract) {
                        this.onSelectFollowup(ri.item);
                      }
                    })
                })
                .key((f: CopilotFollowupUi, idx: number) => `${idx}_${f.id ?? ''}_${f.label}_${f.primary === true ? 1 : 0}_${this.dimFollowups ? 1 : 0}`)
            }
            .width('100%')
          }
        }
        .width('95%')
        .padding({ left: 12, right: 12, top: 10, bottom: 10 })
        .borderRadius(14)
        .backgroundColor(
          this.message.role === 'error' ? this.palette().dangerSoft : this.palette().surfaceAlt
        )
        .border({
          width: 1,
          color: this.message.role === 'error' ? this.palette().danger : this.palette().border
        })
      }
      .width('100%')
    }
  }
}

/**
 * Shared ArkUI V2 MVD Copilot chat panel for Home Lobby & In-Meeting assistants.
 * Uses CohavoraLazyDataSource + List + Repeat.virtualScroll + @ReusableV2 delegates.
 */
@ComponentV2
export struct CopilotChatPanel {
  @Param themeMode: AppearanceMode = CohavoraTheme.getAppearanceMode();
  @Param appLangCode: string = AppStrings.currentLanguageCode();

  @Param messages: Array<CopilotMessageUi> = [];
  @Param conversationState: CopilotConversationUiState = createIdleCopilotConversationState();
  @Param inMeeting: boolean = false;
  @Param e2eeEnabled: boolean = false;
  @Param endpointConfigured: boolean = false;
  @Param slashCommands: Array<CopilotSlashCommand> = [];
  @Param quickPromptHints: Array<string> = [];
  @Param title: string = '';
  @Param blockedReason: string = '';
  @Param busy: boolean = false;
  @Param profileSummary: string = '';
  @Param pendingImages: Array<CopilotImageAttachment> = [];
  @Param voiceTarget: VoiceInputTarget = VoiceInputTarget.LOBBY;
  @Param voiceInputState: VoiceInputUiState = createIdleVoiceInputState();

  @Event onSend: (text: string, chips: Array<CopilotContextChipKind>) => void =
    (_t: string, _c: Array<CopilotContextChipKind>) => {};
  @Event onSendFollowup: ((followup: CopilotFollowupUi) => void) | undefined = undefined;
  @Event onStop: () => void = () => {};
  @Event onConfirmAction: (actionId: string) => void = (_id: string) => {};
  @Event onRejectAction: (actionId: string) => void = (_id: string) => {};
  @Event onChangeChatMode: (mode: AiChatMode) => void = (_m: AiChatMode) => {};
  @Event onToggleE2eeAuth: (authorized: boolean) => void = (_auth: boolean) => {};
  @Event onCreateSession: () => void = () => {};
  @Event onSwitchSession: (sessionId: string) => void = (_id: string) => {};
  @Event onRenameSession: (sessionId: string, newTitle: string) => void = (_id: string, _title: string) => {};
  @Event onDeleteSession: (sessionId: string) => void = (_id: string) => {};
  @Event onClearSession: () => void = () => {};
  @Event onExportMarkdown: () => void = () => {};
  @Event onRetryLastTurn: () => void = () => {};
  @Event onRegenerateMessage: (messageId: string) => void = (_id: string) => {};
  @Event onEditAndResend: (messageId: string, newText: string, chips: Array<CopilotContextChipKind>) => void =
    (_id: string, _text: string, _chips: Array<CopilotContextChipKind>) => {};
  @Event onToggleChip: (chip: CopilotContextChipKind) => void = (_chip: CopilotContextChipKind) => {};
  @Event onSlashCommand: (command: CopilotSlashCommand) => void = (_cmd: CopilotSlashCommand) => {};
  @Event onOpenAiSettings: () => void = () => {};
  @Event onPickImages: () => void = () => {};
  @Event onRemovePendingImage: (id: string) => void = (_id: string) => {};
  @Event onToggleVoiceInput: () => void = () => {};
  @Event onCancelVoiceInput: () => void = () => {};
  @Event onClearVoiceInputError: () => void = () => {};
  @Event onOpenVoiceSettings: () => void = () => {};
  @Param onClose: (() => void) | undefined = undefined;

  private readonly messagesDataSource: CohavoraLazyDataSource<CopilotMessageUi> =
    new CohavoraLazyDataSource<CopilotMessageUi>();
  private readonly sessionsDataSource: CohavoraLazyDataSource<CopilotSessionSummaryUi> =
    new CohavoraLazyDataSource<CopilotSessionSummaryUi>();
  private readonly messageScroller: Scroller = new Scroller();

  @Local private messagesSnapshot: Array<CopilotMessageUi> = [];
  @Local private sessionsSnapshot: Array<CopilotSessionSummaryUi> = [];
  @Local private draftText: string = '';
  @Local private selectedChips: Array<CopilotContextChipKind> = [];
  @Local private showChipBar: boolean = false;
  @Local private showHistoryDrawer: boolean = false;
  @Local private editingMessageId: string = '';
  @Local private renameTargetSession: CopilotSessionSummaryUi | null = null;
  @Local private renameDraftText: string = '';
  @Local private thinkingToggledIds: Array<string> = [];
  @Local private thinkingToggleValues: Array<boolean> = [];
  @Local private thinkingVersion: number = 0;

  private lastVisibleEnd: number = -1;
  private prevTotalMessages: number = 0;
  private lastExternalSessionId: string = '';
  private lastExternalChipsSig: string = '';
  private lastHandledVoiceSeq: number = 0;
  private lastSyncedSessions: Array<CopilotSessionSummaryUi> = [];
  private hasSyncedSessionsOnce: boolean = false;
  private sessionsSyncDirty: boolean = false;

  aboutToAppear(): void {
    this.lastHandledVoiceSeq = this.voiceInputState.committedSeq;
    this.syncDataSources();
    this.syncSelectedChipsFromState(true);
  }

  @Monitor('voiceInputState')
  onVoiceInputStateChanged(): void {
    const seq: number = this.voiceInputState.committedSeq;
    if (seq > this.lastHandledVoiceSeq) {
      this.lastHandledVoiceSeq = seq;
      if (
        this.voiceInputState.committedTarget === this.voiceTarget &&
        this.voiceInputState.committedText.trim().length > 0
      ) {
        this.draftText = appendVoiceInputText(this.draftText, this.voiceInputState.committedText, 2000);
      }
    }
  }

  @Monitor('messages', 'conversationState')
  onDataPropsChanged(): void {
    this.syncDataSources();
    this.syncSelectedChipsFromState(false);
    this.pruneEditingMessageIfGone();
    this.autoScrollIfNeeded();
  }

  @Monitor('showHistoryDrawer')
  onShowHistoryDrawerChanged(): void {
    if (this.showHistoryDrawer) {
      this.syncSessionsDataSourceIfNeeded();
    }
  }

  private syncDataSources(): void {
    this.messagesDataSource.updateItems(
      this.messages,
      buildMessageKey,
      sameCopilotPanelMessage
    );
    this.messagesSnapshot = this.messagesDataSource.getAllSnapshot();

    if (this.hasSyncedSessionsOnce && !this.showHistoryDrawer && this.isStreamingBusy()) {
      this.sessionsSyncDirty = true;
      return;
    }
    this.syncSessionsDataSourceIfNeeded();
  }

  private syncSessionsDataSourceIfNeeded(): void {
    const nextSessions: Array<CopilotSessionSummaryUi> = this.conversationState.sessions;
    if (
      this.hasSyncedSessionsOnce &&
      !this.sessionsSyncDirty &&
      areSessionSummariesEqual(this.lastSyncedSessions, nextSessions)
    ) {
      return;
    }
    this.sessionsDataSource.updateItems(
      nextSessions,
      sessionKey,
      sameSessionSummary
    );
    this.sessionsSnapshot = this.sessionsDataSource.getAllSnapshot();
    this.lastSyncedSessions = nextSessions.slice();
    this.hasSyncedSessionsOnce = true;
    this.sessionsSyncDirty = false;
  }

  private syncSelectedChipsFromState(forceInitial: boolean): void {
    const sid: string = this.conversationState.activeSessionId;
    const sig: string = this.conversationState.activeChips.join('|');
    if (forceInitial || sid !== this.lastExternalSessionId || sig !== this.lastExternalChipsSig) {
      this.lastExternalSessionId = sid;
      this.lastExternalChipsSig = sig;
      if (this.conversationState.activeChips.length > 0 || !forceInitial) {
        this.selectedChips = this.conversationState.activeChips.slice();
      }
    }
  }

  private pruneEditingMessageIfGone(): void {
    if (this.editingMessageId.length === 0) {
      return;
    }
    let found: boolean = false;
    for (let i: number = 0; i < this.messages.length; i++) {
      if (this.messages[i].id === this.editingMessageId) {
        found = true;
        break;
      }
    }
    if (!found) {
      this.editingMessageId = '';
    }
  }

  private autoScrollIfNeeded(): void {
    const count: number = this.messagesSnapshot.length;
    if (this.showHistoryDrawer || count <= 0) {
      this.prevTotalMessages = count;
      return;
    }
    const lastMsg: CopilotMessageUi = this.messagesSnapshot[count - 1];
    const nearBottom: boolean = this.lastVisibleEnd < 0 || this.lastVisibleEnd >= count - 3;
    if (count > this.prevTotalMessages || (lastMsg.streaming === true && nearBottom)) {
      try {
        this.messageScroller.scrollToIndex(count - 1, count > this.prevTotalMessages, ScrollAlign.END);
      } catch (err) {
        logCopilotUiWarn('autoScroll.scrollToIndex', err as Object);
      }
    }
    this.prevTotalMessages = count;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private isStreamingBusy(): boolean {
    return this.busy || this.conversationState.streaming;
  }

  private canInteract(): boolean {
    return this.blockedReason.trim().length === 0;
  }

  private hasUnresolvedPendingAction(): boolean {
    for (let i: number = 0; i < this.messagesSnapshot.length; i++) {
      const actions: Array<CopilotPendingActionUi> = collectPendingActions(this.messagesSnapshot[i]);
      for (let j: number = 0; j < actions.length; j++) {
        if (actions[j].status === 'pending') {
          return true;
        }
      }
    }
    return false;
  }

  private canCompose(): boolean {
    return this.canInteract() && !this.isStreamingBusy() && !this.hasUnresolvedPendingAction();
  }

  private resolvedPanelTitle(): string {
    if (this.title.trim().length > 0) {
      return this.title;
    }
    return this.inMeeting
      ? copilotTr('default_title_meeting', this.appLangCode)
      : copilotTr('default_title_lobby', this.appLangCode);
  }

  private resolveThinkingExpanded(msg: CopilotMessageUi): boolean {
    const idx: number = this.thinkingToggledIds.indexOf(msg.id);
    if (idx >= 0) {
      return this.thinkingToggleValues[idx];
    }
    return msg.streaming === true && msg.content.trim().length === 0;
  }

  private toggleThinkingExpanded(messageId: string): void {
    let targetMsg: CopilotMessageUi | null = null;
    for (let i: number = 0; i < this.messagesSnapshot.length; i++) {
      if (this.messagesSnapshot[i].id === messageId) {
        targetMsg = this.messagesSnapshot[i];
        break;
      }
    }
    const current: boolean = targetMsg !== null ? this.resolveThinkingExpanded(targetMsg) : false;
    const nextIds: Array<string> = this.thinkingToggledIds.slice();
    const nextVals: Array<boolean> = this.thinkingToggleValues.slice();
    const idx: number = nextIds.indexOf(messageId);
    if (idx >= 0) {
      nextVals[idx] = !current;
    } else {
      nextIds.push(messageId);
      nextVals.push(!current);
    }
    this.thinkingToggledIds = nextIds;
    this.thinkingToggleValues = nextVals;
    this.thinkingVersion += 1;
  }

  private availableContextChips(): Array<CopilotContextChipKind> {
    if (this.inMeeting) {
      return [
        CopilotContextChipKind.MEETING_CHAT,
        CopilotContextChipKind.TRANSCRIPT,
        CopilotContextChipKind.TELEMETRY,
        CopilotContextChipKind.PARTICIPANTS,
        CopilotContextChipKind.SCHEDULE
      ];
    }
    return [CopilotContextChipKind.SCHEDULE];
  }

  private toggleChipSelection(chip: CopilotContextChipKind): void {
    const next: Array<CopilotContextChipKind> = this.selectedChips.slice();
    const idx: number = next.indexOf(chip);
    if (idx >= 0) {
      next.splice(idx, 1);
    } else {
      next.push(chip);
    }
    this.selectedChips = next;
    this.onToggleChip(chip);
  }

  private addChipsIfMissing(chips: Array<CopilotContextChipKind>): void {
    if (chips.length === 0) {
      return;
    }
    const next: Array<CopilotContextChipKind> = this.selectedChips.slice();
    for (let i: number = 0; i < chips.length; i++) {
      const chip: CopilotContextChipKind = chips[i];
      if (next.indexOf(chip) < 0) {
        next.push(chip);
        this.onToggleChip(chip);
      }
    }
    this.selectedChips = next;
  }

  private matchingSlashCommands(): Array<CopilotSlashCommand> {
    if (!this.canCompose()) {
      return [];
    }
    const trimmed: string = this.draftText.trimStart();
    if (!trimmed.startsWith('/') || trimmed.includes('\n') || trimmed.includes(' ')) {
      return [];
    }
    const lower: string = trimmed.toLowerCase();
    const out: Array<CopilotSlashCommand> = [];
    for (let i: number = 0; i < this.slashCommands.length; i++) {
      const cmd: CopilotSlashCommand = this.slashCommands[i];
      if (cmd.inMeetingOnly && !this.inMeeting) {
        continue;
      }
      if (cmd.command.toLowerCase().startsWith(lower)) {
        out.push(cmd);
      }
    }
    return out;
  }

  private findExactImmediateCommand(clean: string): CopilotSlashCommand | null {
    const lower: string = clean.toLowerCase();
    for (let i: number = 0; i < this.slashCommands.length; i++) {
      const cmd: CopilotSlashCommand = this.slashCommands[i];
      if (cmd.inMeetingOnly && !this.inMeeting) {
        continue;
      }
      if (cmd.immediate && cmd.command.toLowerCase() === lower) {
        return cmd;
      }
    }
    return null;
  }

  private executeSlashCommand(cmd: CopilotSlashCommand): void {
    this.onSlashCommand(cmd);
    if (cmd.immediate) {
      this.draftText = '';
      const lower: string = cmd.command.toLowerCase();
      if (lower === '/ask') {
        this.onChangeChatMode(AiChatMode.ASK);
      } else if (lower === '/agent') {
        this.onChangeChatMode(AiChatMode.AGENT);
      } else if (lower === '/clear') {
        this.editingMessageId = '';
        this.onClearSession();
      }
      return;
    }
    this.draftText = cmd.template.slice(0, 2000);
    if (cmd.autoChips.length > 0) {
      this.addChipsIfMissing(cmd.autoChips);
    }
  }

  private submitDraft(): void {
    if (!this.canCompose()) {
      return;
    }
    const clean: string = this.draftText.trim();
    if (clean.length === 0 && this.pendingImages.length === 0) {
      return;
    }
    if (this.editingMessageId.length > 0) {
      if (!this.endpointConfigured || clean.length === 0) {
        return;
      }
      const targetId: string = this.editingMessageId;
      const chipsCopy: Array<CopilotContextChipKind> = this.selectedChips.slice();
      this.editingMessageId = '';
      this.draftText = '';
      this.selectedChips = [];
      this.onEditAndResend(targetId, clean, chipsCopy);
      return;
    }
    if (this.pendingImages.length === 0 && clean.length > 0) {
      const immediate: CopilotSlashCommand | null = this.findExactImmediateCommand(clean);
      if (immediate !== null) {
        this.executeSlashCommand(immediate);
        return;
      }
    }
    if (!this.endpointConfigured) {
      return;
    }
    const chipsToSend: Array<CopilotContextChipKind> = this.selectedChips.slice();
    this.draftText = '';
    this.selectedChips = [];
    this.onSend(clean, chipsToSend);
  }

  private canSubmitDraft(): boolean {
    if (!this.canCompose()) {
      return false;
    }
    const clean: string = this.draftText.trim();
    if (this.editingMessageId.length > 0) {
      return this.endpointConfigured && clean.length > 0;
    }
    if (this.pendingImages.length === 0 && clean.length > 0 && this.findExactImmediateCommand(clean) !== null) {
      return true;
    }
    return this.endpointConfigured && (clean.length > 0 || this.pendingImages.length > 0);
  }

  private isVoiceListening(): boolean {
    return (
      this.voiceInputState.target === this.voiceTarget &&
      this.voiceInputState.phase === VoiceInputPhase.LISTENING
    );
  }

  private isVoiceTranscribing(): boolean {
    return (
      this.voiceInputState.target === this.voiceTarget &&
      this.voiceInputState.phase === VoiceInputPhase.TRANSCRIBING
    );
  }

  private shouldShowVoiceStatusBar(): boolean {
    if (this.voiceInputState.target !== this.voiceTarget) {
      return false;
    }
    return (
      this.voiceInputState.phase === VoiceInputPhase.LISTENING ||
      this.voiceInputState.phase === VoiceInputPhase.TRANSCRIBING ||
      this.voiceInputState.errorMessage.trim().length > 0
    );
  }

  private canPickMoreImages(): boolean {
    return this.canCompose() && this.pendingImages.length < MAX_COPILOT_IMAGES_PER_MESSAGE;
  }

  private shouldShowTrailingBusyCard(): boolean {
    if (!this.isStreamingBusy()) {
      return false;
    }
    if (this.messagesSnapshot.length === 0) {
      return true;
    }
    const last: CopilotMessageUi = this.messagesSnapshot[this.messagesSnapshot.length - 1];
    return last.streaming !== true;
  }

  private latestCompletedAssistantMessageId(): string {
    for (let i: number = this.messagesSnapshot.length - 1; i >= 0; i--) {
      const m: CopilotMessageUi = this.messagesSnapshot[i];
      if (m.role === 'assistant' && m.streaming !== true) {
        return m.id;
      }
    }
    return '';
  }

  private resolvedTrailingFollowups(): Array<CopilotFollowupUi> {
    // Follow-ups are rendered exclusively inside the latest completed assistant message bubble.
    return [];
  }

  @Builder
  private assistantEffect() {
    EffectBackground({
      scene: EffectScene.ASSISTANT,
      phase: this.isStreamingBusy() ? EffectState.PROCESSING : EffectState.IDLE
    })
  }

  @Builder
  private renderTopBar() {
    Column({ space: 8 }) {
      Stack() {
        this.assistantEffect()
        Row({ space: 6 }) {
          Text(this.resolvedPanelTitle())
            .fontSize(15.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          StatusBadgePillV2({
            themeMode: this.themeMode,
            text: this.blockedReason.trim().length > 0
              ? copilotTr('status_paused', this.appLangCode)
              : (this.endpointConfigured
                  ? copilotTr('status_configured', this.appLangCode)
                  : copilotTr('status_unconfigured', this.appLangCode)),
            tone: this.blockedReason.trim().length > 0
              ? StatusBadgeTone.WARNING
              : (this.endpointConfigured ? StatusBadgeTone.SUCCESS : StatusBadgeTone.ACCENT)
          })

          Button(copilotTr('history_btn', this.appLangCode))
            .id(CohavoraTestTags.COPILOT_HISTORY_BTN)
            .height(28)
            .borderRadius(999)
            .padding({ left: 9, right: 9 })
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.showHistoryDrawer ? this.palette().accent : this.palette().text)
            .backgroundColor(this.showHistoryDrawer ? this.palette().accentSoft : this.palette().surfaceAlt)
            .border({
              width: 1,
              color: this.showHistoryDrawer ? this.palette().accent : this.palette().border
            })
            .onClick(() => {
              this.showHistoryDrawer = !this.showHistoryDrawer;
            })

          Button(copilotTr('new_chat_btn', this.appLangCode))
            .id(CohavoraTestTags.COPILOT_NEW_CHAT_BTN)
            .height(28)
            .borderRadius(999)
            .padding({ left: 9, right: 9 })
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.isStreamingBusy() ? this.palette().textMuted : this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .border({ width: 1, color: this.palette().border })
            .enabled(!this.isStreamingBusy())
            .onClick(() => {
              this.editingMessageId = '';
              this.showHistoryDrawer = false;
              this.onCreateSession();
            })

          Button(copilotTr('settings_btn', this.appLangCode))
            .height(28)
            .borderRadius(999)
            .padding({ left: 9, right: 9 })
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .onClick(() => {
              this.onOpenAiSettings();
            })

          if (this.onClose !== undefined) {
            Button('✕')
              .height(28)
              .width(28)
              .padding(0)
              .borderRadius(999)
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('copilot_close_btn'))
              .onClick(() => {
                this.onClose?.();
              })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)
      }
      .width('100%')
      .height(LayoutPolicy.wrapContent)

      if (this.endpointConfigured && this.profileSummary.trim().length > 0) {
        Row({ space: 8 }) {
          Column()
            .width(7)
            .height(7)
            .borderRadius(3.5)
            .backgroundColor(this.palette().accent)
            .accessibilityLevel('no')

          Text(this.profileSummary)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          Row({ space: 3 }) {
            Text(AppStrings.get('copilot_profile_summary_edit'))
              .fontSize(11.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().accent)
            Text('›')
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().accent)
              .accessibilityLevel('no')
          }
          .alignItems(VerticalAlign.Center)
        }
        .id(CohavoraTestTags.COPILOT_PROFILE_SUMMARY_CARD)
        .width('100%')
        .padding({ left: 10, right: 10, top: 7, bottom: 7 })
        .borderRadius(10)
        .backgroundColor(this.palette().surfaceAlt)
        .border({ width: 1, color: this.palette().border })
        .alignItems(VerticalAlign.Center)
        .onClick(() => {
          this.onOpenAiSettings();
        })
      }

      Row({ space: 8 }) {
        Row({ space: 2 }) {
          Text(copilotTr('mode_agent', this.appLangCode))
            .id(CohavoraTestTags.COPILOT_MODE_AGENT_BTN)
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(
              this.conversationState.chatMode === AiChatMode.AGENT
                ? this.palette().onAccent
                : this.palette().textSub
            )
            .padding({ left: 10, right: 10, top: 4, bottom: 4 })
            .borderRadius(999)
            .backgroundColor(
              this.conversationState.chatMode === AiChatMode.AGENT
                ? this.palette().accent
                : Color.Transparent
            )
            .onClick(() => {
              if (!this.isStreamingBusy()) {
                this.onChangeChatMode(AiChatMode.AGENT);
              }
            })

          Text(copilotTr('mode_ask', this.appLangCode))
            .id(CohavoraTestTags.COPILOT_MODE_ASK_BTN)
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(
              this.conversationState.chatMode === AiChatMode.ASK
                ? this.palette().onAccent
                : this.palette().textSub
            )
            .padding({ left: 10, right: 10, top: 4, bottom: 4 })
            .borderRadius(999)
            .backgroundColor(
              this.conversationState.chatMode === AiChatMode.ASK
                ? this.palette().accent
                : Color.Transparent
            )
            .onClick(() => {
              if (!this.isStreamingBusy()) {
                this.onChangeChatMode(AiChatMode.ASK);
              }
            })
        }
        .id(CohavoraTestTags.COPILOT_MODE_TOGGLE)
        .padding(2)
        .borderRadius(999)
        .backgroundColor(this.palette().surfaceAlt)
        .border({ width: 1, color: this.palette().border })

        Blank()

        Button(copilotTr('export_btn', this.appLangCode))
          .height(26)
          .borderRadius(999)
          .padding({ left: 9, right: 9 })
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.messagesSnapshot.length > 0 && !this.isStreamingBusy()
              ? this.palette().textSub
              : this.palette().textMuted
          )
          .backgroundColor(this.palette().surfaceAlt)
          .border({ width: 1, color: this.palette().border })
          .enabled(this.messagesSnapshot.length > 0 && !this.isStreamingBusy())
          .onClick(() => {
            this.onExportMarkdown();
          })

        Button(copilotTr('clear_btn', this.appLangCode))
          .height(26)
          .borderRadius(999)
          .padding({ left: 9, right: 9 })
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.messagesSnapshot.length > 0 && !this.isStreamingBusy()
              ? this.palette().textSub
              : this.palette().textMuted
          )
          .backgroundColor(this.palette().surfaceAlt)
          .border({ width: 1, color: this.palette().border })
          .enabled(this.messagesSnapshot.length > 0 && !this.isStreamingBusy())
          .onClick(() => {
            this.editingMessageId = '';
            this.onClearSession();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
  }

  @Builder
  private renderE2eeBanner() {
    Column({ space: 8 }) {
      Column({ space: 3 }) {
        Text(copilotTr('e2ee_title', this.appLangCode))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(
            this.conversationState.e2eeAuthorized
              ? this.palette().accent
              : this.palette().warning
          )
          .width('100%')

        Text(
          this.conversationState.e2eeAuthorized
            ? copilotTr('e2ee_desc_authorized', this.appLangCode)
            : copilotTr('e2ee_desc_blocked', this.appLangCode)
        )
          .fontSize(11.5)
          .lineHeight(16)
          .fontColor(this.palette().text)
          .width('100%')
      }
      .width('100%')

      Button(
        this.conversationState.e2eeAuthorized
          ? copilotTr('e2ee_revoke_btn', this.appLangCode)
          : copilotTr('e2ee_auth_btn', this.appLangCode)
      )
        .id(CohavoraTestTags.COPILOT_E2EE_AUTH_BTN)
        .height(30)
        .borderRadius(999)
        .padding({ left: 12, right: 12 })
        .fontSize(11.5)
        .fontWeight(FontWeight.Bold)
        .fontColor(
          this.conversationState.e2eeAuthorized
            ? this.palette().text
            : this.palette().onAccent
        )
        .backgroundColor(
          this.conversationState.e2eeAuthorized
            ? this.palette().surface
            : this.palette().accent
        )
        .border({
          width: 1,
          color: this.conversationState.e2eeAuthorized
            ? this.palette().border
            : this.palette().accent
        })
        .enabled(this.canInteract() && !this.isStreamingBusy())
        .onClick(() => {
          this.onToggleE2eeAuth(!this.conversationState.e2eeAuthorized);
        })
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 9, bottom: 9 })
    .borderRadius(12)
    .alignItems(HorizontalAlign.Start)
    .backgroundColor(
      this.conversationState.e2eeAuthorized
        ? this.palette().accentSoft
        : this.palette().warningSoft
    )
    .border({
      width: 1,
      color: this.conversationState.e2eeAuthorized
        ? this.palette().accent
        : this.palette().warning
    })
  }

  @Builder
  private renderHistoryDrawer() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Text(copilotTr('history_title', this.appLangCode))
          .fontSize(14)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        Button(copilotTr('history_back', this.appLangCode))
          .height(28)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .fontSize(11.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().accent)
          .backgroundColor(this.palette().accentSoft)
          .onClick(() => {
            this.showHistoryDrawer = false;
          })
      }
      .width('100%')

      Row({ space: 8 }) {
        Button(AppStrings.get('copilot_history_new_btn'))
          .id(CohavoraTestTags.COPILOT_HISTORY_NEW_BTN)
          .layoutWeight(1)
          .height(36)
          .borderRadius(12)
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.isStreamingBusy() ? this.palette().textMuted : this.palette().onAccent)
          .backgroundColor(this.isStreamingBusy() ? this.palette().surfaceAlt : this.palette().accent)
          .enabled(!this.isStreamingBusy())
          .opacity(this.isStreamingBusy() ? 0.5 : 1.0)
          .onClick(() => {
            this.editingMessageId = '';
            this.showHistoryDrawer = false;
            this.onCreateSession();
          })

        Button(AppStrings.get('copilot_history_export_btn'))
          .id(CohavoraTestTags.COPILOT_HISTORY_EXPORT_BTN)
          .layoutWeight(1)
          .height(36)
          .borderRadius(12)
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.messagesSnapshot.length > 0 && !this.isStreamingBusy()
              ? this.palette().text
              : this.palette().textMuted
          )
          .backgroundColor(this.palette().surface)
          .border({ width: 1, color: this.palette().border })
          .enabled(this.messagesSnapshot.length > 0 && !this.isStreamingBusy())
          .opacity(this.messagesSnapshot.length > 0 && !this.isStreamingBusy() ? 1.0 : 0.45)
          .onClick(() => {
            if (this.messagesSnapshot.length > 0 && !this.isStreamingBusy()) {
              this.onExportMarkdown();
            }
          })
      }
      .width('100%')

      if (this.sessionsSnapshot.length === 0) {
        Column() {
          Text(copilotTr('history_empty', this.appLangCode))
            .fontSize(12.5)
            .lineHeight(18)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
        .width('100%')
        .padding(14)
        .borderRadius(14)
        .backgroundColor(this.palette().surfaceAlt)
        .border({ width: 1, color: this.palette().border })
      } else {
        List({ space: 8 }) {
          Repeat<CopilotSessionSummaryUi>(this.sessionsSnapshot)
            .each((ri: RepeatItem<CopilotSessionSummaryUi>) => {
              ListItem() {
                CopilotHistorySessionDelegate({
                  themeMode: this.themeMode,
                  appLangCode: this.appLangCode,
                  session: ri.item,
                  isActive: ri.item.id === this.conversationState.activeSessionId,
                  busy: this.isStreamingBusy(),
                  onSwitch: (sessionId: string) => {
                    this.editingMessageId = '';
                    this.showHistoryDrawer = false;
                    this.onSwitchSession(sessionId);
                  },
                  onRequestRename: (session: CopilotSessionSummaryUi) => {
                    this.renameTargetSession = session;
                    this.renameDraftText = session.title;
                  },
                  onDelete: (sessionId: string) => {
                    this.onDeleteSession(sessionId);
                  }
                })
              }
            })
            .key((s: CopilotSessionSummaryUi) =>
              `${s.id}_${s.title}_${s.updatedAtMs}_${s.messageCount}_${s.id === this.conversationState.activeSessionId ? 1 : 0}_${this.isStreamingBusy() ? 1 : 0}`
            )
            .virtualScroll(buildRepeatVirtualScrollOptions(this.sessionsSnapshot.length, true))
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
        .edgeEffect(EdgeEffect.Spring)
        .cachedCount(5)
      }
    }
    .width('100%')
    .layoutWeight(1)
  }

  @Builder
  private renderEmptyStateCard() {
    Column({ space: 10 }) {
      Column({ space: 5 }) {
        Text(
          this.inMeeting
            ? copilotTr('empty_in_meeting_title', this.appLangCode)
            : copilotTr('empty_lobby_title', this.appLangCode)
        )
          .fontSize(13)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        Text(
          this.inMeeting
            ? copilotTr('empty_in_meeting_desc', this.appLangCode)
            : copilotTr('empty_lobby_desc', this.appLangCode)
        )
          .fontSize(12)
          .lineHeight(18)
          .fontColor(this.palette().textSub)
          .width('100%')
      }
      .width('100%')
      .padding(12)
      .borderRadius(14)
      .backgroundColor(this.palette().surfaceAlt)
      .border({ width: 1, color: this.palette().border })

      if (this.quickPromptHints.length > 0 && this.canCompose() && this.endpointConfigured) {
        Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
          Repeat<string>(this.quickPromptHints)
            .each((ri: RepeatItem<string>) => {
              Button(ri.item)
                .height(30)
                .borderRadius(999)
                .padding({ left: 10, right: 10 })
                .margin({ right: 6, bottom: 6 })
                .fontSize(11.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().surface)
                .border({ width: 1, color: this.palette().accent })
                .onClick(() => {
                  this.onSend(ri.item, this.selectedChips.slice());
                })
            })
            .key((hint: string, idx: number) => `${idx}_${hint}`)
        }
        .width('100%')
      }
    }
    .width('100%')
  }

  @Builder
  private renderRenameModal() {
    if (this.renameTargetSession !== null) {
      Column() {
        Column({ space: 12 }) {
          Text(copilotTr('rename_title', this.appLangCode))
            .fontSize(15.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          TextInput({
            text: this.renameDraftText,
            placeholder: copilotTr('rename_placeholder', this.appLangCode)
          })
            .width('100%')
            .height(42)
            .borderRadius(12)
            .fontSize(13)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .onChange((val: string) => {
              this.renameDraftText = val.slice(0, 80);
            })

          Row({ space: 8 }) {
            Button(copilotTr('cancel_btn', this.appLangCode))
              .layoutWeight(1)
              .height(36)
              .borderRadius(12)
              .fontSize(12.5)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .onClick(() => {
                this.renameTargetSession = null;
                this.renameDraftText = '';
              })

            Button(copilotTr('confirm_btn', this.appLangCode))
              .layoutWeight(1)
              .height(36)
              .borderRadius(12)
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().onAccent)
              .backgroundColor(this.palette().accent)
              .onClick(() => {
                const target: CopilotSessionSummaryUi | null = this.renameTargetSession;
                const clean: string = this.renameDraftText.trim();
                this.renameTargetSession = null;
                this.renameDraftText = '';
                if (target !== null && clean.length > 0) {
                  this.onRenameSession(target.id, clean);
                }
              })
          }
          .width('100%')
        }
        .width('90%')
        .constraintSize({ maxWidth: 340 })
        .padding(16)
        .borderRadius(16)
        .backgroundColor(this.palette().surface)
        .border({ width: 1, color: this.palette().border })
        .shadow({ radius: 18, color: '#40000000', offsetX: 0, offsetY: 6 })
      }
      .width('100%')
      .height('100%')
      .justifyContent(FlexAlign.Center)
      .alignItems(HorizontalAlign.Center)
      .backgroundColor('#66000000')
    }
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Column({ space: 8 }) {
        this.renderTopBar()

        if (this.showHistoryDrawer) {
          this.renderHistoryDrawer()
        } else {
          if (this.blockedReason.trim().length > 0) {
            Column() {
              Text(this.blockedReason)
                .fontSize(12)
                .lineHeight(18)
                .fontColor(this.palette().text)
                .width('100%')
            }
            .width('100%')
            .padding(12)
            .borderRadius(12)
            .backgroundColor(this.palette().warningSoft)
            .border({ width: 1, color: this.palette().warning })
          } else if (!this.endpointConfigured) {
            Column({ space: 8 }) {
              Text(copilotTr('not_configured_title', this.appLangCode))
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .width('100%')
              Text(copilotTr('not_configured_desc', this.appLangCode))
                .fontSize(12)
                .lineHeight(17)
                .fontColor(this.palette().text)
                .width('100%')
              Button(copilotTr('go_settings_btn', this.appLangCode))
                .width('100%')
                .height(36)
                .borderRadius(12)
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  this.onOpenAiSettings();
                })
            }
            .width('100%')
            .padding(12)
            .borderRadius(14)
            .backgroundColor(this.palette().accentSoft)
            .border({ width: 1, color: this.palette().accent })
          }

          if (this.inMeeting && this.e2eeEnabled) {
            this.renderE2eeBanner()
          }

          List({ space: 10, scroller: this.messageScroller }) {
            if (this.messagesSnapshot.length === 0 && !this.isStreamingBusy()) {
              ListItem() {
                this.renderEmptyStateCard()
              }
            }

            Repeat<CopilotMessageUi>(this.messagesSnapshot)
              .each((ri: RepeatItem<CopilotMessageUi>) => {
                ListItem() {
                  CopilotPanelMessageDelegate({
                    themeMode: this.themeMode,
                    appLangCode: this.appLangCode,
                    message: ri.item,
                    thinkingExpanded: this.resolveThinkingExpanded(ri.item),
                    canInteract: this.canCompose(),
                    canRetryLastTurn: this.conversationState.canRetryLastTurn,
                    showFollowups: ri.item.id === this.latestCompletedAssistantMessageId() &&
                      !this.hasUnresolvedPendingAction() &&
                      this.editingMessageId.length === 0,
                    dimFollowups: this.draftText.trim().length > 0 || this.pendingImages.length > 0,
                    onToggleThinking: (messageId: string) => {
                      this.toggleThinkingExpanded(messageId);
                    },
                    onConfirmAction: (actionId: string) => {
                      this.onConfirmAction(actionId);
                    },
                    onRejectAction: (actionId: string) => {
                      this.onRejectAction(actionId);
                    },
                    onRegenerate: (messageId: string) => {
                      this.onRegenerateMessage(messageId);
                    },
                    onRetryLastTurn: () => {
                      this.onRetryLastTurn();
                    },
                    onEditAndResend: (msg: CopilotMessageUi) => {
                      this.editingMessageId = msg.id;
                      this.draftText = msg.content.slice(0, 2000);
                      this.selectedChips = msg.contextChips !== undefined ? msg.contextChips.slice() : [];
                    },
                    onSelectFollowup: (followup: CopilotFollowupUi) => {
                      if (followup.submitMode === CopilotFollowupSubmitMode.PREFILL) {
                        const existing: string = this.draftText.trimEnd();
                        this.draftText = existing.length === 0
                          ? followup.prompt.slice(0, 2000)
                          : `${existing}\n${followup.prompt}`.slice(0, 2000);
                      } else if (this.onSendFollowup !== undefined) {
                        this.onSendFollowup(followup);
                      } else {
                        this.onSend(followup.prompt, []);
                      }
                    }
                  })
                }
              })
              .key((msg: CopilotMessageUi) =>
                `${msg.id}_${this.thinkingVersion}_${this.resolveThinkingExpanded(msg) ? 1 : 0}_${this.canCompose() ? 1 : 0}_${this.conversationState.canRetryLastTurn ? 1 : 0}_${msg.id === this.latestCompletedAssistantMessageId() ? 1 : 0}_${this.draftText.trim().length > 0 || this.pendingImages.length > 0 ? 1 : 0}`
              )
              .virtualScroll(buildRepeatVirtualScrollOptions(this.messagesSnapshot.length, true))

            if (this.shouldShowTrailingBusyCard()) {
              ListItem() {
                Row({ space: 8 }) {
                  LoadingProgress()
                    .width(16)
                    .height(16)
                    .color(this.palette().accent)
                    .accessibilityLevel('no')
                  Text(copilotTr('processing_hint', this.appLangCode))
                    .fontSize(12.5)
                    .fontColor(this.palette().textSub)
                }
                .width('100%')
                .padding(12)
                .borderRadius(14)
                .backgroundColor(this.palette().surfaceAlt)
              }
            }
          }
          .width('100%')
          .layoutWeight(1)
          .scrollBar(BarState.Off)
          .edgeEffect(EdgeEffect.Spring)
          .cachedCount(5)
          .onScrollIndex((_start: number, end: number) => {
            this.lastVisibleEnd = end;
          })

          if (this.resolvedTrailingFollowups().length > 0) {
            Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
              Repeat<CopilotFollowupUi>(this.resolvedTrailingFollowups())
                .each((ri: RepeatItem<CopilotFollowupUi>) => {
                  Button(ri.item.primary === true ? `✓ ${ri.item.label}` : `${ri.item.label} ›`)
                    .id(ri.item.primary === true ? CohavoraTestTags.COPILOT_CONFIRM_FOLLOWUP_CHIP : undefined)
                    .height(30)
                    .borderRadius(999)
                    .padding({ left: 11, right: 11 })
                    .margin({ right: 6, bottom: 4 })
                    .fontSize(11.5)
                    .fontWeight(ri.item.primary === true ? FontWeight.Bold : FontWeight.Medium)
                    .fontColor(ri.item.primary === true ? this.palette().onAccent : this.palette().accent)
                    .backgroundColor(ri.item.primary === true ? this.palette().accent : this.palette().surface)
                    .border(
                      ri.item.primary === true
                        ? { width: 0 }
                        : { width: 1, color: this.palette().accent }
                    )
                    .enabled(this.canCompose())
                    .onClick(() => {
                      if (this.canCompose()) {
                        this.onSend(ri.item.prompt, this.selectedChips.slice());
                      }
                    })
                })
                .key((f: CopilotFollowupUi, idx: number) => `topf_${idx}_${f.label}_${f.primary === true ? 1 : 0}`)
            }
            .width('100%')
          }

          if (this.editingMessageId.length > 0) {
            Row({ space: 8 }) {
              Text(copilotTr('editing_banner', this.appLangCode))
                .fontSize(11.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().accent)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)

              Text('✕')
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .padding({ left: 6, right: 4, top: 2, bottom: 2 })
                .accessibilityText(AppStrings.get('a11y_btn_close'))
                .onClick(() => {
                  this.editingMessageId = '';
                  this.draftText = '';
                })
            }
            .width('100%')
            .padding({ left: 10, right: 10, top: 6, bottom: 6 })
            .borderRadius(10)
            .backgroundColor(this.palette().accentSoft)
            .border({ width: 1, color: this.palette().accent })
          }

          if (this.shouldShowVoiceStatusBar()) {
            CopilotVoiceStatusBar({
              themeMode: this.themeMode,
              voiceInputState: this.voiceInputState,
              expectedTarget: this.voiceTarget,
              onOpenVoiceSettings: () => {
                this.onOpenVoiceSettings();
              },
              onClearError: () => {
                this.onClearVoiceInputError();
              },
              onCancel: () => {
                this.onCancelVoiceInput();
              },
              onFinish: () => {
                this.onToggleVoiceInput();
              }
            })
          }

          if (this.matchingSlashCommands().length > 0) {
            Column({ space: 4 }) {
              Text(copilotTr('slash_title', this.appLangCode))
                .fontSize(10.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().textMuted)
                .padding({ left: 10, right: 10, top: 4 })
                .width('100%')

              List({ space: 2 }) {
                Repeat<CopilotSlashCommand>(this.matchingSlashCommands())
                  .each((ri: RepeatItem<CopilotSlashCommand>) => {
                    ListItem() {
                      Row({ space: 8 }) {
                        Text(ri.item.command)
                          .fontSize(12.5)
                          .fontWeight(FontWeight.Bold)
                          .fontFamily('monospace')
                          .fontColor(this.palette().accent)
                        Text(ri.item.description)
                          .fontSize(11.5)
                          .fontColor(this.palette().textSub)
                          .maxLines(1)
                          .textOverflow({ overflow: TextOverflow.Ellipsis })
                          .layoutWeight(1)
                      }
                      .width('100%')
                      .padding({ left: 10, right: 10, top: 8, bottom: 8 })
                      .onClick(() => {
                        this.executeSlashCommand(ri.item);
                      })
                    }
                  })
                  .key((cmd: CopilotSlashCommand) => cmd.command)
              }
              .width('100%')
              .constraintSize({ maxHeight: 165 })
              .scrollBar(BarState.Off)
            }
            .id(CohavoraTestTags.COPILOT_SLASH_MENU)
            .width('100%')
            .padding({ bottom: 4 })
            .borderRadius(12)
            .backgroundColor(this.palette().surface)
            .border({ width: 1, color: this.palette().border })
          }

          Column({ space: 6 }) {
            Row({ space: 8 }) {
              Button(copilotTr('context_btn', this.appLangCode))
                .id(CohavoraTestTags.COPILOT_CONTEXT_BTN)
                .height(28)
                .borderRadius(999)
                .padding({ left: 10, right: 10 })
                .fontSize(11)
                .fontWeight(FontWeight.Bold)
                .fontColor(
                  this.showChipBar || this.selectedChips.length > 0
                    ? this.palette().accent
                    : this.palette().textSub
                )
                .backgroundColor(
                  this.showChipBar || this.selectedChips.length > 0
                    ? this.palette().accentSoft
                    : this.palette().surfaceAlt
                )
                .border({
                  width: 1,
                  color: this.showChipBar || this.selectedChips.length > 0
                    ? this.palette().accent
                    : this.palette().border
                })
                .enabled(this.canCompose())
                .onClick(() => {
                  this.showChipBar = !this.showChipBar;
                })

              Button(`${AppStrings.get('copilot_add_image_btn')} ${this.pendingImages.length}/${MAX_COPILOT_IMAGES_PER_MESSAGE}`)
                .id(CohavoraTestTags.COPILOT_ADD_IMAGE_BTN)
                .height(28)
                .borderRadius(999)
                .padding({ left: 10, right: 10 })
                .fontSize(11)
                .fontWeight(FontWeight.Bold)
                .fontColor(
                  this.pendingImages.length > 0
                    ? this.palette().accent
                    : (this.canPickMoreImages() ? this.palette().textSub : this.palette().textMuted)
                )
                .backgroundColor(
                  this.pendingImages.length > 0 ? this.palette().accentSoft : this.palette().surfaceAlt
                )
                .border({
                  width: 1,
                  color: this.pendingImages.length > 0 ? this.palette().accent : this.palette().border
                })
                .enabled(this.canPickMoreImages())
                .opacity(this.canPickMoreImages() ? 1.0 : 0.5)
                .onClick(() => {
                  if (this.canPickMoreImages()) {
                    this.onPickImages();
                  }
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            if (this.selectedChips.length > 0) {
              Scroll() {
                Row({ space: 6 }) {
                  Repeat<CopilotContextChipKind>(this.selectedChips)
                    .each((ri: RepeatItem<CopilotContextChipKind>) => {
                      Text(`${copilotContextChipHashTag(ri.item)} ✕`)
                        .fontSize(11)
                        .fontFamily('monospace')
                        .fontWeight(FontWeight.Medium)
                        .fontColor(this.palette().accent)
                        .padding({ left: 8, right: 8, top: 4, bottom: 4 })
                        .borderRadius(999)
                        .backgroundColor(this.palette().accentSoft)
                        .border({ width: 1, color: this.palette().accent })
                        .onClick(() => {
                          if (this.canCompose()) {
                            this.toggleChipSelection(ri.item);
                          }
                        })
                    })
                    .key((chip: CopilotContextChipKind) => `sel_${chip}`)
                }
              }
              .scrollable(ScrollDirection.Horizontal)
              .scrollBar(BarState.Off)
              .width('100%')
            }

            if (this.showChipBar) {
              Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
                Repeat<CopilotContextChipKind>(this.availableContextChips())
                  .each((ri: RepeatItem<CopilotContextChipKind>) => {
                    Text(`${copilotContextChipHashTag(ri.item)} · ${chipLabel(ri.item, this.appLangCode)}`)
                      .fontSize(11)
                      .fontWeight(
                        this.selectedChips.indexOf(ri.item) >= 0
                          ? FontWeight.Bold
                          : FontWeight.Medium
                      )
                      .fontColor(
                        this.selectedChips.indexOf(ri.item) >= 0
                          ? this.palette().onAccent
                          : this.palette().textSub
                      )
                      .padding({ left: 9, right: 9, top: 5, bottom: 5 })
                      .margin({ right: 6, bottom: 6 })
                      .borderRadius(999)
                      .backgroundColor(
                        this.selectedChips.indexOf(ri.item) >= 0
                          ? this.palette().accent
                          : this.palette().surfaceAlt
                      )
                      .border({
                        width: 1,
                        color: this.selectedChips.indexOf(ri.item) >= 0
                          ? this.palette().accent
                          : this.palette().border
                      })
                      .onClick(() => {
                        if (this.canCompose()) {
                          this.toggleChipSelection(ri.item);
                        }
                      })
                  })
                  .key((chip: CopilotContextChipKind) => `avail_${chip}_${this.selectedChips.indexOf(chip) >= 0 ? 1 : 0}`)
              }
              .id(CohavoraTestTags.COPILOT_CHIP_BAR)
              .width('100%')
            }
          }
          .width('100%')

          if (this.pendingImages.length > 0) {
            Scroll() {
              Row({ space: 8 }) {
                Repeat<CopilotImageAttachment>(this.pendingImages)
                  .each((ri: RepeatItem<CopilotImageAttachment>) => {
                    Column({ space: 3 }) {
                      Stack({ alignContent: Alignment.TopEnd }) {
                        Stack({ alignContent: Alignment.BottomStart }) {
                          if (ri.item.base64Data.trim().length > 0) {
                            Image(copilotImageToDataUrl(ri.item))
                              .width(54)
                              .height(54)
                              .borderRadius(10)
                              .objectFit(ImageFit.Cover)
                              .autoResize(true)
                              .backgroundColor(this.palette().surfaceAlt)
                              .border({ width: 1, color: this.palette().border })
                          } else {
                            Column() {
                              Text('🖼')
                                .fontSize(16)
                                .fontColor(this.palette().textMuted)
                                .accessibilityLevel('no')
                            }
                            .width(54)
                            .height(54)
                            .borderRadius(10)
                            .backgroundColor(this.palette().surfaceAlt)
                            .border({ width: 1, color: this.palette().border })
                            .justifyContent(FlexAlign.Center)
                            .alignItems(HorizontalAlign.Center)
                            .accessibilityLevel('no')
                          }
                        }
                        .width(60)
                        .height(60)

                        Column() {
                          Text('✕')
                            .fontSize(10)
                            .fontWeight(FontWeight.Bold)
                            .fontColor('#FFFFFFFF')
                            .accessibilityLevel('no')
                        }
                        .width(18)
                        .height(18)
                        .borderRadius(9)
                        .backgroundColor(this.palette().danger)
                        .justifyContent(FlexAlign.Center)
                        .alignItems(HorizontalAlign.Center)
                        .accessibilityText(AppStrings.get('a11y_btn_close'))
                        .onClick(() => {
                          if (this.canCompose()) {
                            this.onRemovePendingImage(ri.item.id);
                          }
                        })
                      }
                      .width(60)
                      .height(60)

                      Text(`${ri.item.width}x${ri.item.height}`)
                        .fontSize(9.5)
                        .fontColor(this.palette().textMuted)
                        .maxLines(1)
                    }
                    .alignItems(HorizontalAlign.Center)
                  })
                  .key((img: CopilotImageAttachment, idx: number) =>
                    `${idx}_${img.id}_${img.width}_${img.height}_${img.base64Data.length > 0 ? 1 : 0}`
                  )
              }
            }
            .scrollable(ScrollDirection.Horizontal)
            .scrollBar(BarState.Off)
            .width('100%')
          }

          Row({ space: 8 }) {
            TextArea({
              placeholder: copilotTr('input_placeholder', this.appLangCode),
              text: this.draftText
            })
              .id(CohavoraTestTags.COPILOT_INPUT)
              .layoutWeight(1)
              .maxLines(4)
              .constraintSize({ minHeight: 42, maxHeight: 112 })
              .fontSize(13)
              .lineHeight(18)
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .placeholderFont({ size: 13 })
              .backgroundColor(this.palette().surfaceAlt)
              .borderRadius(12)
              .padding({ left: 12, right: 12, top: 10, bottom: 10 })
              .barState(BarState.Auto)
              .enabled(this.canCompose())
              .onChange((val: string) => {
                this.draftText = val.slice(0, 2000);
              })
              .onSubmit(() => {
                if (this.canSubmitDraft()) {
                  this.submitDraft();
                }
              })

            Button() {
              if (this.isVoiceListening()) {
                Column()
                  .width(12)
                  .height(12)
                  .borderRadius(3)
                  .backgroundColor('#FFFFFFFF')
                  .accessibilityLevel('no')
              } else if (this.isVoiceTranscribing()) {
                LoadingProgress()
                  .width(18)
                  .height(18)
                  .color(this.palette().accent)
                  .accessibilityLevel('no')
              } else {
                Shape() {
                  Path()
                    .commands('M12 3 A3 3 0 0 1 15 6 V11 A3 3 0 0 1 9 11 V6 A3 3 0 0 1 12 3 Z')
                    .stroke(
                      this.canCompose() && !this.isVoiceTranscribing()
                        ? this.palette().accent
                        : this.palette().textMuted
                    )
                    .strokeWidth(1.8)
                    .fill(Color.Transparent)
                  Path()
                    .commands('M6.5 11 A5.5 5.5 0 0 0 17.5 11')
                    .stroke(
                      this.canCompose() && !this.isVoiceTranscribing()
                        ? this.palette().accent
                        : this.palette().textMuted
                    )
                    .strokeWidth(1.8)
                    .strokeLineCap(LineCapStyle.Round)
                    .fill(Color.Transparent)
                  Path()
                    .commands('M12 16.5 V20 M9 20 H15')
                    .stroke(
                      this.canCompose() && !this.isVoiceTranscribing()
                        ? this.palette().accent
                        : this.palette().textMuted
                    )
                    .strokeWidth(1.8)
                    .strokeLineCap(LineCapStyle.Round)
                    .fill(Color.Transparent)
                }
                .viewPort({ x: 0, y: 0, width: 24, height: 24 })
                .width(20)
                .height(20)
                .accessibilityLevel('no')
              }
            }
            .id(CohavoraTestTags.COPILOT_VOICE_BTN)
            .width(42)
            .height(42)
            .padding(0)
            .borderRadius(12)
            .backgroundColor(
              this.isVoiceListening()
                ? this.palette().danger
                : this.palette().surfaceAlt
            )
            .border({
              width: 1,
              color: this.isVoiceListening() ? this.palette().danger : this.palette().border
            })
            .enabled(this.canCompose() && !this.isVoiceTranscribing())
            .opacity(this.canCompose() && !this.isVoiceTranscribing() ? 1.0 : 0.55)
            .accessibilityText(
              this.isVoiceListening()
                ? AppStrings.get('copilot_voice_stop_tooltip')
                : AppStrings.get('copilot_voice_mic_tooltip')
            )
            .onClick(() => {
              if (this.canCompose() && !this.isVoiceTranscribing()) {
                this.onToggleVoiceInput();
              }
            })

            if (this.isStreamingBusy()) {
              Button(copilotTr('stop_btn', this.appLangCode))
                .id(CohavoraTestTags.COPILOT_STOP_BTN)
                .height(42)
                .borderRadius(12)
                .padding({ left: 14, right: 14 })
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .backgroundColor(this.palette().danger)
                .onClick(() => {
                  this.onStop();
                })
            } else {
              Button(copilotTr('send_btn', this.appLangCode))
                .id(CohavoraTestTags.COPILOT_SEND_BTN)
                .height(42)
                .borderRadius(12)
                .padding({ left: 14, right: 14 })
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .enabled(this.canSubmitDraft())
                .opacity(this.canSubmitDraft() ? 1.0 : 0.5)
                .accessibilityText(AppStrings.get('a11y_btn_send'))
                .onClick(() => {
                  this.submitDraft();
                })
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Bottom)
        }
      }
      .width('100%')
      .height('100%')

      this.renderRenameModal()
    }
    .id(CohavoraTestTags.COPILOT_PANEL)
    .width('100%')
    .height('100%')
  }
}
