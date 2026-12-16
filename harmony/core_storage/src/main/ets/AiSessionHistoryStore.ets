// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { fileIo } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { JSON, util } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import {
  CopilotContextChipKind,
  CopilotFollowupUi,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotPendingActionStatus,
  CopilotPendingActionUi,
  CopilotRole,
  CopilotSessionSummaryUi,
  CopilotToolStepStatus,
  CopilotToolStepUi,
  copilotContextChipHashTag
} from 'core_model';
import { AccountScope } from './AccountScope';

export const MAX_PERSISTED_AI_SESSIONS: number = 20;
export const MAX_MESSAGES_PER_AI_SESSION: number = 100;
export const MAX_AI_SESSION_FILE_BYTES: number = 8 * 1024 * 1024;

const NO_BACKUP_DIR_NAME: string = 'no_backup';
const AI_SESSIONS_DIR_NAME: string = 'ai-sessions';
const GUEST_SCOPE: string = 'guest';
const STORAGE_SCHEMA_VERSION: number = 1;
const SAFE_SCOPE_REGEX: RegExp = /^[A-Za-z0-9_-]{1,64}$/;

export interface PersistedCopilotSession {
  id: string;
  title: string;
  updatedAtMs: number;
  messages: Array<CopilotMessageUi>;
}

export interface PersistedCopilotHistory {
  activeSessionId: string;
  sessions: Array<PersistedCopilotSession>;
}

/**
 * Multi-session AI Copilot chat history store isolated per AccountScope.
 * Writes atomically via temp file + fsyncSync + renameSync, enforces session/message/byte limits,
 * standardizes streaming flags to false on disk, and strips extraneous binary fields.
 */
export class AiSessionHistoryStore {
  private static sharedInstance: AiSessionHistoryStore | null = null;
  private readonly baseDir: string;
  // Only a missing or successfully decoded archive may be replaced by autosave.
  private checkedPath: string = '';
  private canSave: boolean = false;
  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  public static getShared(context: common.Context): AiSessionHistoryStore {
    if (AiSessionHistoryStore.sharedInstance === null) {
      let storeCtx: common.Context = context;
      try {
        const appCtx = context.getApplicationContext();
        if (appCtx !== undefined && appCtx !== null) {
          storeCtx = appCtx;
        }
      } catch (ctxErr) {
        CohavoraLogger.warn('AiSessionHistoryStore', 'getApplicationContext', ctxErr as Object);
      }
      AiSessionHistoryStore.sharedInstance = new AiSessionHistoryStore(storeCtx);
    }
    return AiSessionHistoryStore.sharedInstance;
  }

  constructor(context: common.Context) {
    this.baseDir = `${context.filesDir}/${NO_BACKUP_DIR_NAME}/${AI_SESSIONS_DIR_NAME}`;
  }

  public static resolveScopeKey(serverBaseUrl: string, userId: string): string {
    const cleanUser: string = userId.trim();
    if (cleanUser.length === 0) {
      return GUEST_SCOPE;
    }
    return AccountScope.create(serverBaseUrl, cleanUser).scopeKey;
  }

  public static toSessionSummary(session: PersistedCopilotSession): CopilotSessionSummaryUi {
    return {
      id: session.id,
      title: session.title,
      updatedAtMs: session.updatedAtMs,
      messageCount: session.messages.length
    };
  }

  public load(scopeKey: string): PersistedCopilotHistory {
    const targetPath: string = this.sessionFilePath(scopeKey);
    this.checkedPath = targetPath;
    this.canSave = false;
    const bakPath: string = `${targetPath}.bak`;
    try {
      let readPath: string = targetPath;
      if (!fileIo.accessSync(targetPath)) {
        if (fileIo.accessSync(bakPath)) {
          readPath = bakPath;
        } else {
          this.canSave = true;
          return { activeSessionId: '', sessions: [] };
        }
      }
      const stat: fileIo.Stat = fileIo.statSync(readPath);
      if (stat.size <= 0 || stat.size > MAX_AI_SESSION_FILE_BYTES) {
        return { activeSessionId: '', sessions: [] };
      }

      const file: fileIo.File = fileIo.openSync(readPath, fileIo.OpenMode.READ_ONLY);
      let rawText: string = '';
      try {
        const buf: ArrayBuffer = new ArrayBuffer(stat.size);
        const bytesRead: number = fileIo.readSync(file.fd, buf);
        if (bytesRead !== stat.size) return { activeSessionId: '', sessions: [] };
        rawText = this.decoder.decodeToString(new Uint8Array(buf, 0, bytesRead));
      } finally {
        fileIo.closeSync(file);
      }

      const parsed: Object | null = JSON.parse(rawText);
      const root: Record<string, Object> | null = this.asRecord(parsed);
      if (root === null) {
        return { activeSessionId: '', sessions: [] };
      }
      const version: number = this.readNum(root, 'version', 0);
      if (version !== STORAGE_SCHEMA_VERSION || !Array.isArray(root['sessions'])) {
        return { activeSessionId: '', sessions: [] };
      }

      const rawActiveId: string = this.readStr(root, 'activeSessionId', '').trim();
      const rawSessions: Array<Object> = this.readArr(root, 'sessions');
      const sessions: Array<PersistedCopilotSession> = [];
      const seenIds: Set<string> = new Set<string>();

      for (let i: number = 0; i < rawSessions.length; i++) {
        const rec: Record<string, Object> | null = this.asRecord(rawSessions[i]);
        if (rec === null) {
          continue;
        }
        const rawId: string = this.readStr(rec, 'id', this.readStr(rec, 'sessionId', '')).trim();
        if (rawId.length === 0 || seenIds.has(rawId)) {
          continue;
        }
        seenIds.add(rawId);

        const title: string = this.readStr(rec, 'title', '');
        const updatedAtMs: number = this.readNum(rec, 'updatedAtMs', 0);
        const rawMsgs: Array<Object> = this.readArr(rec, 'messages');
        const parsedMsgs: Array<CopilotMessageUi> = [];
        for (let m: number = 0; m < rawMsgs.length; m++) {
          const msgRec: Record<string, Object> | null = this.asRecord(rawMsgs[m]);
          if (msgRec === null) {
            continue;
          }
          parsedMsgs.push(this.deserializeMessage(msgRec));
        }

        const boundedMsgs: Array<CopilotMessageUi> =
          parsedMsgs.length > MAX_MESSAGES_PER_AI_SESSION
            ? parsedMsgs.slice(parsedMsgs.length - MAX_MESSAGES_PER_AI_SESSION)
            : parsedMsgs;

        sessions.push({
          id: rawId,
          title: title,
          updatedAtMs: updatedAtMs,
          messages: boundedMsgs
        });
        if (sessions.length >= MAX_PERSISTED_AI_SESSIONS) {
          break;
        }
      }

      let resolvedActiveId: string = '';
      if (rawActiveId.length > 0 && seenIds.has(rawActiveId)) {
        resolvedActiveId = rawActiveId;
      } else if (sessions.length > 0) {
        resolvedActiveId = sessions[0].id;
      }

      if (readPath === bakPath) {
        try {
          fileIo.renameSync(bakPath, targetPath);
        } catch (restoreErr) {
          CohavoraLogger.warn('AiSessionHistoryStore', 'restoreHistoryBackup', restoreErr as Object);
        }
      }
      this.canSave = true;
      return {
        activeSessionId: resolvedActiveId,
        sessions: sessions
      };
    } catch (err) {
      CohavoraLogger.warn('AiSessionHistoryStore', 'loadHistory', err as Object);
      return { activeSessionId: '', sessions: [] };
    }
  }

  public save(scopeKey: string, data: PersistedCopilotHistory): boolean {
    const targetPath: string = this.sessionFilePath(scopeKey);
    // History may have been disabled when the account was opened.
    if (this.checkedPath !== targetPath) this.load(scopeKey);
    if (!this.canSave || !this.ensureBaseDirExists()) {
      return false;
    }

    const prepared: PersistedCopilotHistory = this.prepareBoundedHistory(data);
    const payloadBytes: Uint8Array = this.fitWithinByteLimit(prepared);

    const tmpPath: string = `${targetPath}.tmp`;
    const outBuf: ArrayBuffer = new ArrayBuffer(payloadBytes.byteLength);
    new Uint8Array(outBuf).set(payloadBytes);

    let tmpFile: fileIo.File | null = null;
    try {
      tmpFile = fileIo.openSync(
        tmpPath,
        fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
      );
      fileIo.writeSync(tmpFile.fd, outBuf);
      fileIo.fsyncSync(tmpFile.fd);
    } catch (writeErr) {
      CohavoraLogger.error('AiSessionHistoryStore', 'writeTempHistory', writeErr as Object);
      if (tmpFile !== null) {
        try {
          fileIo.closeSync(tmpFile);
        } catch (cErr) {
          CohavoraLogger.warn('AiSessionHistoryStore', 'closeTempFileOnError', cErr as Object);
        }
        tmpFile = null;
      }
      this.tryUnlink(tmpPath);
      return false;
    }

    try {
      fileIo.closeSync(tmpFile);
    } catch (closeErr) {
      CohavoraLogger.error('AiSessionHistoryStore', 'closeTempHistory', closeErr as Object);
      this.tryUnlink(tmpPath);
      return false;
    }

    const bakPath: string = `${targetPath}.bak`;
    try {
      fileIo.renameSync(tmpPath, targetPath);
      this.tryUnlink(bakPath);
      return true;
    } catch (renErr) {
      CohavoraLogger.debug(
        'AiSessionHistoryStore',
        'renameRetry',
        CohavoraLogger.formatSafeError(renErr as Object)
      );
      let hadTarget: boolean = false;
      try {
        hadTarget = fileIo.accessSync(targetPath);
      } catch (_accErr) {
        hadTarget = false;
      }
      if (hadTarget) {
        this.tryUnlink(bakPath);
        try {
          fileIo.renameSync(targetPath, bakPath);
        } catch (bakErr) {
          CohavoraLogger.error('AiSessionHistoryStore', 'backupHistoryFile', bakErr as Object);
          this.tryUnlink(tmpPath);
          return false;
        }
      }
      try {
        fileIo.renameSync(tmpPath, targetPath);
        if (hadTarget) {
          this.tryUnlink(bakPath);
        }
        return true;
      } catch (retryErr) {
        CohavoraLogger.error('AiSessionHistoryStore', 'renameHistoryFile', retryErr as Object);
        if (hadTarget) {
          try {
            fileIo.renameSync(bakPath, targetPath);
          } catch (restoreErr) {
            CohavoraLogger.error('AiSessionHistoryStore', 'restoreHistoryBackup', restoreErr as Object);
          }
        }
        this.tryUnlink(tmpPath);
        return false;
      }
    }
  }

  public clear(scopeKey: string): boolean {
    const targetPath: string = this.sessionFilePath(scopeKey);
    const tmpPath: string = `${targetPath}.tmp`;
    const bakPath: string = `${targetPath}.bak`;
    // Keep the primary archive if a stale sidecar could survive the clear.
    const cleared: boolean = this.tryUnlink(tmpPath) && this.tryUnlink(bakPath) && this.tryUnlink(targetPath);
    if (this.checkedPath === targetPath) this.canSave = cleared;
    return cleared;
  }

  public exportSessionMarkdown(session: PersistedCopilotSession): string {
    const lines: Array<string> = [];
    const rawTitle: string = session.title.trim();
    const title: string = rawTitle.length > 0 ? rawTitle : this.deriveFallbackTitle(session.messages);
    lines.push(`# ${title}`);
    if (session.updatedAtMs > 0) {
      lines.push(`_Updated: ${this.formatIsoDateTime(session.updatedAtMs)}_`);
    }
    lines.push('');

    for (let i: number = 0; i < session.messages.length; i++) {
      const msg: CopilotMessageUi = session.messages[i];
      const roleLabel: string = msg.role === 'user'
        ? '## User'
        : (msg.role === 'error' ? '## Error' : '## Assistant');
      const timeSuffix: string = msg.createdAtMs > 0
        ? ` (${this.formatTimeOnly(msg.createdAtMs)})`
        : '';
      lines.push(`${roleLabel}${timeSuffix}`);

      if (msg.contextChips !== undefined && msg.contextChips.length > 0) {
        const tags: Array<string> = [];
        for (let c: number = 0; c < msg.contextChips.length; c++) {
          tags.push(copilotContextChipHashTag(msg.contextChips[c]));
        }
        lines.push(`> Context: ${tags.join(', ')}`);
        lines.push('');
      }

      const cleanThinking: string = msg.thinking !== undefined ? msg.thinking.trim() : '';
      const thinkingDurationMs: number =
        msg.thinkingDurationMs !== undefined && Number.isFinite(msg.thinkingDurationMs)
          ? msg.thinkingDurationMs
          : 0;
      if (cleanThinking.length > 0) {
        if (thinkingDurationMs > 0) {
          const secs: string = (thinkingDurationMs / 1000.0).toFixed(1);
          lines.push(`> **Thinking** (${secs}s):`);
        } else {
          lines.push('> **Thinking**:');
        }
        const thinkLines: Array<string> = cleanThinking.split(/\r?\n/);
        for (let t: number = 0; t < thinkLines.length; t++) {
          lines.push(`> ${thinkLines[t]}`);
        }
        lines.push('');
      } else if (thinkingDurationMs > 0) {
        const secs: string = (thinkingDurationMs / 1000.0).toFixed(1);
        lines.push(`> **Thinking** (${secs}s)`);
        lines.push('');
      }

      if (msg.toolSteps !== undefined && msg.toolSteps.length > 0) {
        for (let s: number = 0; s < msg.toolSteps.length; s++) {
          const step: CopilotToolStepUi = msg.toolSteps[s];
          const summaryTrimmed: string = step.summary.trim();
          const summarySuffix: string = summaryTrimmed.length > 0 ? ` — ${summaryTrimmed}` : '';
          lines.push(`- [${step.status}] \`${step.toolId}\` ${step.label}${summarySuffix}`);
        }
        lines.push('');
      }

      const body: string = msg.content.trim();
      if (body.length > 0) {
        lines.push(body);
      }

      if (msg.images !== undefined && msg.images.length > 0) {
        const names: Array<string> = [];
        for (let k: number = 0; k < msg.images.length; k++) {
          const rawName: string = msg.images[k].fileName.trim();
          names.push(rawName.length > 0 ? rawName : 'image');
        }
        lines.push(`_Attachments: ${names.join(', ')}_`);
      }

      if (msg.role === 'error' || (msg.errorText !== undefined && msg.errorText.trim().length > 0)) {
        const errDetail: string = msg.errorText !== undefined ? msg.errorText.trim() : '';
        lines.push(errDetail.length > 0 ? `> [Error] ${errDetail}` : '> [Error]');
      }

      lines.push('');
    }

    return lines.join('\n').trimEnd() + '\n';
  }

  private deriveFallbackTitle(messages: Array<CopilotMessageUi>): string {
    for (let i: number = 0; i < messages.length; i++) {
      const m: CopilotMessageUi = messages[i];
      if (m.role === 'user') {
        const clean: string = m.content.trim().replace(/\r?\n/g, ' ').trim();
        if (clean.length > 0) {
          return clean.length > 40 ? `${clean.slice(0, 37)}...` : clean;
        }
      }
    }
    return 'Copilot Session';
  }

  private pad2(n: number): string {
    return n < 10 ? `0${n}` : String(n);
  }

  private formatIsoDateTime(ms: number): string {
    const d: Date = new Date(ms);
    return (
      `${d.getFullYear()}-${this.pad2(d.getMonth() + 1)}-${this.pad2(d.getDate())} ` +
      `${this.pad2(d.getHours())}:${this.pad2(d.getMinutes())}`
    );
  }

  private formatTimeOnly(ms: number): string {
    const d: Date = new Date(ms);
    return `${this.pad2(d.getHours())}:${this.pad2(d.getMinutes())}:${this.pad2(d.getSeconds())}`;
  }

  private ensureBaseDirExists(): boolean {
    try {
      if (fileIo.accessSync(this.baseDir)) {
        return true;
      }
    } catch (accErr) {
      CohavoraLogger.debug(
        'AiSessionHistoryStore',
        'accessBaseDir',
        CohavoraLogger.formatSafeError(accErr as Object)
      );
    }
    try {
      fileIo.mkdirSync(this.baseDir, true);
      return true;
    } catch (mkErr) {
      CohavoraLogger.warn('AiSessionHistoryStore', 'mkdirBaseDir', mkErr as Object);
      try {
        return fileIo.accessSync(this.baseDir);
      } catch (reErr) {
        CohavoraLogger.warn('AiSessionHistoryStore', 'recheckBaseDir', reErr as Object);
        return false;
      }
    }
  }

  private tryUnlink(filePath: string): boolean {
    try {
      if (fileIo.accessSync(filePath)) {
        fileIo.unlinkSync(filePath);
      }
      return true;
    } catch (err) {
      CohavoraLogger.warn('AiSessionHistoryStore', 'unlinkFile', err as Object);
      return false;
    }
  }

  private prepareBoundedHistory(data: PersistedCopilotHistory): PersistedCopilotHistory {
    const validSessions: Array<PersistedCopilotSession> = [];
    const seenIds: Set<string> = new Set<string>();
    for (let i: number = 0; i < data.sessions.length; i++) {
      const s: PersistedCopilotSession = data.sessions[i];
      const cleanId: string = s.id.trim();
      if (cleanId.length === 0 || seenIds.has(cleanId)) {
        continue;
      }
      seenIds.add(cleanId);

      const startIdx: number =
        s.messages.length > MAX_MESSAGES_PER_AI_SESSION
          ? s.messages.length - MAX_MESSAGES_PER_AI_SESSION
          : 0;
      const normalizedMsgs: Array<CopilotMessageUi> = [];
      for (let m: number = startIdx; m < s.messages.length; m++) {
        normalizedMsgs.push(this.normalizeMessageForDisk(s.messages[m]));
      }
      validSessions.push({
        id: cleanId,
        title: s.title,
        updatedAtMs: Number.isFinite(s.updatedAtMs) ? s.updatedAtMs : 0,
        messages: normalizedMsgs
      });
    }

    validSessions.sort((a: PersistedCopilotSession, b: PersistedCopilotSession): number =>
      b.updatedAtMs - a.updatedAtMs
    );
    const boundedSessions: Array<PersistedCopilotSession> =
      validSessions.length > MAX_PERSISTED_AI_SESSIONS
        ? validSessions.slice(0, MAX_PERSISTED_AI_SESSIONS)
        : validSessions;

    const cleanActive: string = data.activeSessionId.trim();
    let resolvedActiveId: string = '';
    for (let i: number = 0; i < boundedSessions.length; i++) {
      if (boundedSessions[i].id === cleanActive) {
        resolvedActiveId = cleanActive;
        break;
      }
    }
    if (resolvedActiveId.length === 0 && boundedSessions.length > 0) {
      resolvedActiveId = boundedSessions[0].id;
    }

    return {
      activeSessionId: resolvedActiveId,
      sessions: boundedSessions
    };
  }

  private fitWithinByteLimit(history: PersistedCopilotHistory): Uint8Array {
    let encoded: Uint8Array = this.encodeHistoryPayload(history);
    if (encoded.byteLength <= MAX_AI_SESSION_FILE_BYTES) {
      return encoded;
    }

    // Precompute message byte footprints to trim oldest entries in O(N) before final exact verification.
    const msgByteCosts: Array<Array<number>> = [];
    for (let i: number = 0; i < history.sessions.length; i++) {
      const msgs: Array<CopilotMessageUi> = history.sessions[i].messages;
      const costs: Array<number> = [];
      for (let j: number = 0; j < msgs.length; j++) {
        const msgJson: string = JSON.stringify(this.serializeMessage(msgs[j]));
        costs.push(this.encoder.encodeInto(msgJson).byteLength + 1);
      }
      msgByteCosts.push(costs);
    }

    let estimatedBytes: number = encoded.byteLength;
    while (estimatedBytes > MAX_AI_SESSION_FILE_BYTES && history.sessions.length > 0) {
      const oldestIdx: number = history.sessions.length - 1;
      const oldestSession: PersistedCopilotSession = history.sessions[oldestIdx];
      const oldestCosts: Array<number> = msgByteCosts[oldestIdx];
      if (oldestSession.messages.length > 0) {
        oldestSession.messages.shift();
        const droppedCost: number = oldestCosts.shift() ?? 0;
        estimatedBytes -= droppedCost;
        if (oldestSession.messages.length === 0 && history.sessions.length > 1) {
          history.sessions.pop();
          msgByteCosts.pop();
          estimatedBytes -= 64;
        }
      } else if (history.sessions.length > 1) {
        history.sessions.pop();
        msgByteCosts.pop();
        estimatedBytes -= 64;
      } else {
        if (oldestSession.title.length > 256) {
          oldestSession.title = oldestSession.title.slice(0, 256);
        }
        if (oldestSession.id.length > 128) {
          oldestSession.id = oldestSession.id.slice(0, 128);
        }
        break;
      }
    }

    this.reconcileActiveIdAfterTrim(history);
    encoded = this.encodeHistoryPayload(history);

    // Exact safety pass in case wrapper overhead kept payload slightly over 8MB.
    while (encoded.byteLength > MAX_AI_SESSION_FILE_BYTES && history.sessions.length > 0) {
      const oldestIdx: number = history.sessions.length - 1;
      const oldestSession: PersistedCopilotSession = history.sessions[oldestIdx];
      if (oldestSession.messages.length > 0) {
        oldestSession.messages.shift();
        if (oldestSession.messages.length === 0 && history.sessions.length > 1) {
          history.sessions.pop();
        }
      } else {
        history.sessions.pop();
      }
      this.reconcileActiveIdAfterTrim(history);
      encoded = this.encodeHistoryPayload(history);
    }

    return encoded;
  }

  private reconcileActiveIdAfterTrim(history: PersistedCopilotHistory): void {
    if (history.sessions.length === 0) {
      history.activeSessionId = '';
      return;
    }
    for (let i: number = 0; i < history.sessions.length; i++) {
      if (history.sessions[i].id === history.activeSessionId) {
        return;
      }
    }
    history.activeSessionId = history.sessions[0].id;
  }

  private encodeHistoryPayload(history: PersistedCopilotHistory): Uint8Array {
    const sessionsArr: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < history.sessions.length; i++) {
      const s: PersistedCopilotSession = history.sessions[i];
      const msgsArr: Array<Record<string, Object>> = [];
      for (let j: number = 0; j < s.messages.length; j++) {
        msgsArr.push(this.serializeMessage(s.messages[j]));
      }
      const sObj: Record<string, Object> = {};
      sObj['id'] = s.id;
      sObj['title'] = s.title;
      sObj['updatedAtMs'] = s.updatedAtMs;
      sObj['messages'] = msgsArr;
      sessionsArr.push(sObj);
    }

    const root: Record<string, Object> = {};
    root['version'] = STORAGE_SCHEMA_VERSION;
    root['activeSessionId'] = history.activeSessionId;
    root['sessions'] = sessionsArr;
    return this.encoder.encodeInto(JSON.stringify(root));
  }

  private normalizeMessageForDisk(msg: CopilotMessageUi): CopilotMessageUi {
    const normalized: CopilotMessageUi = {
      id: String(msg.id ?? ''),
      role: this.normalizeRole(msg.role),
      content: String(msg.content ?? ''),
      createdAtMs: Number.isFinite(msg.createdAtMs) ? msg.createdAtMs : 0,
      streaming: false
    };

    if (msg.pendingAction !== undefined) {
      normalized.pendingAction = this.clonePendingAction(msg.pendingAction);
    }
    if (msg.pendingActions !== undefined && msg.pendingActions.length > 0) {
      const clonedActions: Array<CopilotPendingActionUi> = [];
      for (let i: number = 0; i < msg.pendingActions.length; i++) {
        clonedActions.push(this.clonePendingAction(msg.pendingActions[i]));
      }
      normalized.pendingActions = clonedActions;
    }
    if (typeof msg.thinking === 'string' && msg.thinking.length > 0) {
      normalized.thinking = msg.thinking;
    }
    if (typeof msg.thinkingDurationMs === 'number' && Number.isFinite(msg.thinkingDurationMs)) {
      normalized.thinkingDurationMs = msg.thinkingDurationMs;
    }
    if (msg.toolSteps !== undefined && msg.toolSteps.length > 0) {
      const clonedSteps: Array<CopilotToolStepUi> = [];
      for (let i: number = 0; i < msg.toolSteps.length; i++) {
        clonedSteps.push(this.cloneToolStep(msg.toolSteps[i]));
      }
      normalized.toolSteps = clonedSteps;
    }
    if (msg.followups !== undefined && msg.followups.length > 0) {
      const clonedFollowups: Array<CopilotFollowupUi> = [];
      for (let i: number = 0; i < msg.followups.length; i++) {
        clonedFollowups.push(this.cloneFollowup(msg.followups[i]));
      }
      normalized.followups = clonedFollowups;
    }
    if (typeof msg.canceled === 'boolean') {
      normalized.canceled = msg.canceled;
    }
    if (typeof msg.errorText === 'string' && msg.errorText.length > 0) {
      normalized.errorText = msg.errorText;
    }
    if (msg.images !== undefined && msg.images.length > 0) {
      const clonedImages: Array<CopilotImageAttachment> = [];
      for (let i: number = 0; i < msg.images.length; i++) {
        clonedImages.push(this.cloneImageAttachmentForDisk(msg.images[i]));
      }
      normalized.images = clonedImages;
    }
    if (msg.contextChips !== undefined && msg.contextChips.length > 0) {
      const chips: Array<CopilotContextChipKind> = [];
      for (let i: number = 0; i < msg.contextChips.length; i++) {
        const chip: CopilotContextChipKind | null = this.normalizeContextChip(msg.contextChips[i]);
        if (chip !== null) {
          chips.push(chip);
        }
      }
      if (chips.length > 0) {
        normalized.contextChips = chips;
      }
    }

    return normalized;
  }

  private serializeMessage(msg: CopilotMessageUi): Record<string, Object> {
    const clean: CopilotMessageUi = this.normalizeMessageForDisk(msg);
    const obj: Record<string, Object> = {};
    obj['id'] = clean.id;
    obj['role'] = clean.role;
    obj['content'] = clean.content;
    obj['createdAtMs'] = clean.createdAtMs;
    obj['streaming'] = false;

    if (clean.pendingAction !== undefined) {
      obj['pendingAction'] = this.pendingActionToRecord(clean.pendingAction);
    }
    if (clean.pendingActions !== undefined && clean.pendingActions.length > 0) {
      const arr: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < clean.pendingActions.length; i++) {
        arr.push(this.pendingActionToRecord(clean.pendingActions[i]));
      }
      obj['pendingActions'] = arr;
    }
    if (clean.thinking !== undefined) {
      obj['thinking'] = clean.thinking;
    }
    if (clean.thinkingDurationMs !== undefined) {
      obj['thinkingDurationMs'] = clean.thinkingDurationMs;
    }
    if (clean.toolSteps !== undefined && clean.toolSteps.length > 0) {
      const arr: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < clean.toolSteps.length; i++) {
        arr.push(this.toolStepToRecord(clean.toolSteps[i]));
      }
      obj['toolSteps'] = arr;
    }
    if (clean.followups !== undefined && clean.followups.length > 0) {
      const arr: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < clean.followups.length; i++) {
        arr.push(this.followupToRecord(clean.followups[i]));
      }
      obj['followups'] = arr;
    }
    if (clean.canceled !== undefined) {
      obj['canceled'] = clean.canceled;
    }
    if (clean.errorText !== undefined) {
      obj['errorText'] = clean.errorText;
    }
    if (clean.images !== undefined && clean.images.length > 0) {
      const arr: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < clean.images.length; i++) {
        arr.push(this.imageAttachmentToRecord(clean.images[i]));
      }
      obj['images'] = arr;
    }
    if (clean.contextChips !== undefined && clean.contextChips.length > 0) {
      const arr: Array<string> = [];
      for (let i: number = 0; i < clean.contextChips.length; i++) {
        arr.push(clean.contextChips[i]);
      }
      obj['contextChips'] = arr;
    }
    return obj;
  }

  private deserializeMessage(rec: Record<string, Object>): CopilotMessageUi {
    const msg: CopilotMessageUi = {
      id: this.readStr(rec, 'id', ''),
      role: this.normalizeRole(this.readStr(rec, 'role', 'user')),
      content: this.readStr(rec, 'content', ''),
      createdAtMs: this.readNum(rec, 'createdAtMs', 0),
      streaming: false
    };

    const paRec: Record<string, Object> | null = this.asRecord(rec['pendingAction']);
    if (paRec !== null) {
      msg.pendingAction = this.recordToPendingAction(paRec);
    }

    const paList: Array<Object> = this.readArr(rec, 'pendingActions');
    if (paList.length > 0) {
      const parsedActions: Array<CopilotPendingActionUi> = [];
      for (let i: number = 0; i < paList.length; i++) {
        const itemRec: Record<string, Object> | null = this.asRecord(paList[i]);
        if (itemRec !== null) {
          parsedActions.push(this.recordToPendingAction(itemRec));
        }
      }
      if (parsedActions.length > 0) {
        msg.pendingActions = parsedActions;
      }
    }

    const thinking: string = this.readStr(rec, 'thinking', '');
    if (thinking.length > 0) {
      msg.thinking = thinking;
    }

    if (rec['thinkingDurationMs'] !== undefined && rec['thinkingDurationMs'] !== null) {
      const dur: number = this.readNum(rec, 'thinkingDurationMs', -1);
      if (dur >= 0) {
        msg.thinkingDurationMs = dur;
      }
    }

    const stepsList: Array<Object> = this.readArr(rec, 'toolSteps');
    if (stepsList.length > 0) {
      const parsedSteps: Array<CopilotToolStepUi> = [];
      for (let i: number = 0; i < stepsList.length; i++) {
        const sRec: Record<string, Object> | null = this.asRecord(stepsList[i]);
        if (sRec !== null) {
          parsedSteps.push(this.recordToToolStep(sRec));
        }
      }
      if (parsedSteps.length > 0) {
        msg.toolSteps = parsedSteps;
      }
    }

    const followupsList: Array<Object> = this.readArr(rec, 'followups');
    if (followupsList.length > 0) {
      const parsedFollowups: Array<CopilotFollowupUi> = [];
      for (let i: number = 0; i < followupsList.length; i++) {
        const fRec: Record<string, Object> | null = this.asRecord(followupsList[i]);
        if (fRec !== null) {
          const fu: CopilotFollowupUi = this.recordToFollowup(fRec);
          if (fu.label.length > 0 || fu.prompt.length > 0) {
            parsedFollowups.push(fu);
          }
        }
      }
      if (parsedFollowups.length > 0) {
        msg.followups = parsedFollowups;
      }
    }

    if (rec['canceled'] !== undefined && rec['canceled'] !== null) {
      msg.canceled = this.readBool(rec, 'canceled', false);
    }

    const errorText: string = this.readStr(rec, 'errorText', '');
    if (errorText.length > 0) {
      msg.errorText = errorText;
    }

    const imagesList: Array<Object> = this.readArr(rec, 'images');
    if (imagesList.length > 0) {
      const parsedImages: Array<CopilotImageAttachment> = [];
      for (let i: number = 0; i < imagesList.length; i++) {
        const imgRec: Record<string, Object> | null = this.asRecord(imagesList[i]);
        if (imgRec !== null) {
          parsedImages.push(this.recordToImageAttachment(imgRec));
        }
      }
      if (parsedImages.length > 0) {
        msg.images = parsedImages;
      }
    }

    const chipsList: Array<Object> = this.readArr(rec, 'contextChips');
    if (chipsList.length > 0) {
      const parsedChips: Array<CopilotContextChipKind> = [];
      for (let i: number = 0; i < chipsList.length; i++) {
        const chip: CopilotContextChipKind | null = this.normalizeContextChip(String(chipsList[i] ?? ''));
        if (chip !== null) {
          parsedChips.push(chip);
        }
      }
      if (parsedChips.length > 0) {
        msg.contextChips = parsedChips;
      }
    }

    return msg;
  }

  private cloneImageAttachmentForDisk(img: CopilotImageAttachment): CopilotImageAttachment {
    const rawW: number = Number(img.width);
    const rawH: number = Number(img.height);
    const rawSize: number = Number(img.originalSizeBytes);
    return {
      id: String(img.id ?? ''),
      fileName: String(img.fileName ?? ''),
      mimeType: String(img.mimeType ?? ''),
      base64Data: '',
      width: Number.isFinite(rawW) && rawW > 0 ? Math.round(rawW) : 0,
      height: Number.isFinite(rawH) && rawH > 0 ? Math.round(rawH) : 0,
      originalSizeBytes: Number.isFinite(rawSize) && rawSize > 0 ? Math.round(rawSize) : 0
    };
  }

  private imageAttachmentToRecord(img: CopilotImageAttachment): Record<string, Object> {
    const rec: Record<string, Object> = {};
    rec['id'] = img.id;
    rec['fileName'] = img.fileName;
    rec['mimeType'] = img.mimeType;
    rec['base64Data'] = '';
    rec['width'] = img.width;
    rec['height'] = img.height;
    rec['originalSizeBytes'] = img.originalSizeBytes;
    return rec;
  }

  private recordToImageAttachment(rec: Record<string, Object>): CopilotImageAttachment {
    const rawW: number = this.readNum(rec, 'width', 0);
    const rawH: number = this.readNum(rec, 'height', 0);
    const rawSize: number = this.readNum(rec, 'originalSizeBytes', 0);
    return {
      id: this.readStr(rec, 'id', ''),
      fileName: this.readStr(rec, 'fileName', ''),
      mimeType: this.readStr(rec, 'mimeType', ''),
      base64Data: '',
      width: rawW > 0 ? Math.round(rawW) : 0,
      height: rawH > 0 ? Math.round(rawH) : 0,
      originalSizeBytes: rawSize > 0 ? Math.round(rawSize) : 0
    };
  }

  private clonePendingAction(pa: CopilotPendingActionUi): CopilotPendingActionUi {
    const out: CopilotPendingActionUi = {
      id: String(pa.id ?? ''),
      toolId: String(pa.toolId ?? ''),
      preview: String(pa.preview ?? ''),
      status: this.normalizePendingActionStatus(pa.status),
      resultText: String(pa.resultText ?? '')
    };
    if (typeof pa.callId === 'string' && pa.callId.length > 0) {
      out.callId = pa.callId;
    }
    if (typeof pa.inMeeting === 'boolean') {
      out.inMeeting = pa.inMeeting;
    }
    return out;
  }

  private pendingActionToRecord(pa: CopilotPendingActionUi): Record<string, Object> {
    const rec: Record<string, Object> = {};
    rec['id'] = pa.id;
    rec['toolId'] = pa.toolId;
    rec['preview'] = pa.preview;
    rec['status'] = pa.status;
    rec['resultText'] = pa.resultText;
    if (pa.callId !== undefined) {
      rec['callId'] = pa.callId;
    }
    if (pa.inMeeting !== undefined) {
      rec['inMeeting'] = pa.inMeeting;
    }
    return rec;
  }

  private recordToPendingAction(rec: Record<string, Object>): CopilotPendingActionUi {
    const out: CopilotPendingActionUi = {
      id: this.readStr(rec, 'id', ''),
      toolId: this.readStr(rec, 'toolId', ''),
      preview: this.readStr(rec, 'preview', ''),
      status: this.normalizePendingActionStatus(this.readStr(rec, 'status', 'pending')),
      resultText: this.readStr(rec, 'resultText', '')
    };
    const callId: string = this.readStr(rec, 'callId', '');
    if (callId.length > 0) {
      out.callId = callId;
    }
    if (rec['inMeeting'] !== undefined && rec['inMeeting'] !== null) {
      out.inMeeting = this.readBool(rec, 'inMeeting', false);
    }
    return out;
  }

  private cloneToolStep(step: CopilotToolStepUi): CopilotToolStepUi {
    const out: CopilotToolStepUi = {
      id: String(step.id ?? ''),
      toolId: String(step.toolId ?? ''),
      label: String(step.label ?? ''),
      status: this.normalizeToolStepStatus(step.status),
      summary: String(step.summary ?? '')
    };
    if (typeof step.pendingId === 'string' && step.pendingId.length > 0) {
      out.pendingId = step.pendingId;
    }
    return out;
  }

  private toolStepToRecord(step: CopilotToolStepUi): Record<string, Object> {
    const rec: Record<string, Object> = {};
    rec['id'] = step.id;
    rec['toolId'] = step.toolId;
    rec['label'] = step.label;
    rec['status'] = step.status;
    rec['summary'] = step.summary;
    if (step.pendingId !== undefined) {
      rec['pendingId'] = step.pendingId;
    }
    return rec;
  }

  private recordToToolStep(rec: Record<string, Object>): CopilotToolStepUi {
    const out: CopilotToolStepUi = {
      id: this.readStr(rec, 'id', ''),
      toolId: this.readStr(rec, 'toolId', ''),
      label: this.readStr(rec, 'label', ''),
      status: this.normalizeToolStepStatus(this.readStr(rec, 'status', 'failed')),
      summary: this.readStr(rec, 'summary', '')
    };
    const pendingId: string = this.readStr(rec, 'pendingId', '');
    if (pendingId.length > 0) {
      out.pendingId = pendingId;
    }
    return out;
  }

  private cloneFollowup(fu: CopilotFollowupUi): CopilotFollowupUi {
    const out: CopilotFollowupUi = {
      label: String(fu.label ?? ''),
      prompt: String(fu.prompt ?? '')
    };
    if (typeof fu.primary === 'boolean') {
      out.primary = fu.primary;
    }
    return out;
  }

  private followupToRecord(fu: CopilotFollowupUi): Record<string, Object> {
    const rec: Record<string, Object> = {};
    rec['label'] = fu.label;
    rec['prompt'] = fu.prompt;
    if (fu.primary !== undefined) {
      rec['primary'] = fu.primary;
    }
    return rec;
  }

  private recordToFollowup(rec: Record<string, Object>): CopilotFollowupUi {
    const out: CopilotFollowupUi = {
      label: this.readStr(rec, 'label', ''),
      prompt: this.readStr(rec, 'prompt', '')
    };
    if (rec['primary'] !== undefined && rec['primary'] !== null) {
      out.primary = this.readBool(rec, 'primary', false);
    }
    return out;
  }

  private normalizeRole(raw: string): CopilotRole {
    const clean: string = raw.trim().toLowerCase();
    if (clean === 'assistant') {
      return 'assistant';
    }
    if (clean === 'error') {
      return 'error';
    }
    return 'user';
  }

  private normalizePendingActionStatus(raw: string): CopilotPendingActionStatus {
    const clean: string = raw.trim().toLowerCase();
    if (clean === 'confirmed') {
      return 'confirmed';
    }
    if (clean === 'rejected') {
      return 'rejected';
    }
    if (clean === 'executed') {
      return 'executed';
    }
    if (clean === 'failed') {
      return 'failed';
    }
    return 'pending';
  }

  private normalizeToolStepStatus(raw: string): CopilotToolStepStatus {
    const clean: string = raw.trim().toLowerCase();
    if (clean === 'running') {
      return 'running';
    }
    if (clean === 'pending') {
      return 'pending';
    }
    if (clean === 'done') {
      return 'done';
    }
    if (clean === 'rejected') {
      return 'rejected';
    }
    return 'failed';
  }

  private normalizeContextChip(raw: string): CopilotContextChipKind | null {
    const clean: string = raw.trim().toLowerCase();
    if (clean === CopilotContextChipKind.MEETING_CHAT || clean === '#meeting-chat') {
      return CopilotContextChipKind.MEETING_CHAT;
    }
    if (clean === CopilotContextChipKind.TRANSCRIPT || clean === '#transcript') {
      return CopilotContextChipKind.TRANSCRIPT;
    }
    if (clean === CopilotContextChipKind.TELEMETRY || clean === '#telemetry') {
      return CopilotContextChipKind.TELEMETRY;
    }
    if (clean === CopilotContextChipKind.PARTICIPANTS || clean === '#participants') {
      return CopilotContextChipKind.PARTICIPANTS;
    }
    if (clean === CopilotContextChipKind.SCHEDULE || clean === '#schedule') {
      return CopilotContextChipKind.SCHEDULE;
    }
    return null;
  }

  private sessionFilePath(scopeKey: string): string {
    return `${this.baseDir}/${this.sanitizeScopeKey(scopeKey)}.json`;
  }

  private sanitizeScopeKey(rawScope: string): string {
    const trimmed: string = rawScope.trim();
    if (trimmed.length === 0) {
      return GUEST_SCOPE;
    }
    if (SAFE_SCOPE_REGEX.test(trimmed)) {
      return trimmed;
    }
    return this.sha256HexPrefix32(trimmed);
  }

  private sha256HexPrefix32(input: string): string {
    try {
      const md: cryptoFramework.Md = cryptoFramework.createMd('SHA256');
      const data: Uint8Array = this.encoder.encodeInto(input);
      md.updateSync({ data: data });
      const digest: cryptoFramework.DataBlob = md.digestSync();
      let hex: string = '';
      const bytes: Uint8Array = digest.data;
      const limit: number = bytes.length < 16 ? bytes.length : 16;
      for (let i: number = 0; i < limit; i++) {
        const b: number = bytes[i] & 0xff;
        hex += (b < 0x10 ? '0' : '') + b.toString(16);
      }
      if (hex.length > 0) {
        return hex;
      }
    } catch (hashErr) {
      CohavoraLogger.warn('AiSessionHistoryStore', 'sha256ScopeKey', hashErr as Object);
    }
    // Deterministic alphanumeric fallback if crypto Md is unavailable in a test stub.
    let fallback: string = '';
    for (let i: number = 0; i < input.length && fallback.length < 48; i++) {
      const code: number = input.charCodeAt(i);
      const isSafe: boolean =
        (code >= 0x30 && code <= 0x39) ||
        (code >= 0x41 && code <= 0x5a) ||
        (code >= 0x61 && code <= 0x7a) ||
        code === 0x5f ||
        code === 0x2d;
      fallback += isSafe ? input.charAt(i) : '_';
    }
    return fallback.length > 0 ? fallback : GUEST_SCOPE;
  }

  private asRecord(val: Object | null | undefined): Record<string, Object> | null {
    if (val === null || val === undefined || typeof val !== 'object' || Array.isArray(val)) {
      return null;
    }
    return val as Record<string, Object>;
  }

  private readStr(rec: Record<string, Object>, key: string, fallback: string): string {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    return String(val);
  }

  private readNum(rec: Record<string, Object>, key: string, fallback: number): number {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    const parsed: number = Number(val);
    return Number.isFinite(parsed) ? parsed : fallback;
  }

  private readBool(rec: Record<string, Object>, key: string, fallback: boolean): boolean {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    if (typeof val === 'boolean') {
      return val;
    }
    const s: string = String(val).trim().toLowerCase();
    if (s === 'true' || s === '1') {
      return true;
    }
    if (s === 'false' || s === '0') {
      return false;
    }
    return fallback;
  }

  private readArr(rec: Record<string, Object>, key: string): Array<Object> {
    const val: Object | undefined = rec[key];
    if (Array.isArray(val)) {
      return val as Array<Object>;
    }
    return [];
  }
}
