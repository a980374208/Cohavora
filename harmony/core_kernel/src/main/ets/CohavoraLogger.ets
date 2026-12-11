// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessError } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { BusinessNativeBridge } from './BusinessNativeBridge';

const MAX_TAG_BYTES: number = 31;
const MAX_SAFE_DETAIL_CHARS: number = 512;
const PRE_INIT_DETAIL: string = '<detail-suppressed-pre-init>';

/**
 * Unified redacting logger for HarmonyOS ArkTS modules.
 * - Domain 0xD001, ASCII tag truncated to <= 31 bytes.
 * - Before native runtime initialization (`setNativeReady(true)`), detail/error payloads
 *   are suppressed to `<detail-suppressed-pre-init>` without calling NAPI.
 * - After initialization, all detail/error payloads pass through `BusinessNativeBridge.redactLogText`.
 */
export class CohavoraLogger {
  public static readonly DOMAIN: number = 0xD001;
  private static nativeReady: boolean = false;

  public static setNativeReady(ready: boolean): void {
    CohavoraLogger.nativeReady = ready;
  }

  public static isNativeReady(): boolean {
    return CohavoraLogger.nativeReady;
  }

  public static debug(tag: string, op: string, detail?: string): void {
    const safeTag: string = CohavoraLogger.normalizeTag(tag);
    const safeOp: string = CohavoraLogger.normalizeOp(op);
    if (!CohavoraLogger.nativeReady) {
      CohavoraLogger.emitDebug(safeTag, safeOp, PRE_INIT_DETAIL);
      return;
    }
    const safeDetail: string = detail !== undefined && detail.length > 0
      ? CohavoraLogger.redactBounded(detail)
      : '';
    CohavoraLogger.emitDebug(safeTag, safeOp, safeDetail);
  }

  public static info(tag: string, op: string, detail?: string): void {
    const safeTag: string = CohavoraLogger.normalizeTag(tag);
    const safeOp: string = CohavoraLogger.normalizeOp(op);
    if (!CohavoraLogger.nativeReady) {
      CohavoraLogger.emitInfo(safeTag, safeOp, PRE_INIT_DETAIL);
      return;
    }
    const safeDetail: string = detail !== undefined && detail.length > 0
      ? CohavoraLogger.redactBounded(detail)
      : '';
    CohavoraLogger.emitInfo(safeTag, safeOp, safeDetail);
  }

  public static warn(tag: string, op: string, err?: Object | string): void {
    const safeTag: string = CohavoraLogger.normalizeTag(tag);
    const safeOp: string = CohavoraLogger.normalizeOp(op);
    const safeErr: string = CohavoraLogger.nativeReady
      ? CohavoraLogger.formatSafeError(err)
      : PRE_INIT_DETAIL;
    CohavoraLogger.emitWarn(safeTag, safeOp, safeErr);
  }

  public static error(tag: string, op: string, err?: Object | string): void {
    const safeTag: string = CohavoraLogger.normalizeTag(tag);
    const safeOp: string = CohavoraLogger.normalizeOp(op);
    const safeErr: string = CohavoraLogger.nativeReady
      ? CohavoraLogger.formatSafeError(err)
      : PRE_INIT_DETAIL;
    CohavoraLogger.emitError(safeTag, safeOp, safeErr);
  }

  public static formatSafeError(err: Object | string | undefined): string {
    if (err === undefined || err === null) {
      return '';
    }
    if (!CohavoraLogger.nativeReady) {
      return PRE_INIT_DETAIL;
    }
    const raw: string = CohavoraLogger.extractRawError(err);
    if (raw.length === 0) {
      return '';
    }
    return CohavoraLogger.redactBounded(raw);
  }

  private static normalizeTag(tag: string): string {
    const trimmed: string = tag.trim();
    if (trimmed.length === 0) {
      return 'Cohavora';
    }
    let out: string = '';
    for (let i: number = 0; i < trimmed.length && out.length < MAX_TAG_BYTES; i++) {
      const code: number = trimmed.charCodeAt(i);
      out += (code >= 0x20 && code <= 0x7E) ? trimmed.charAt(i) : '_';
    }
    return out.length > 0 ? out : 'Cohavora';
  }

  private static normalizeOp(op: string): string {
    const trimmed: string = op.trim();
    return trimmed.length > 0 ? trimmed.slice(0, 128) : 'op';
  }

  private static extractRawError(err: Object | string): string {
    if (typeof err === 'string') {
      return err;
    }
    if (err instanceof Error) {
      const name: string = err.name.trim();
      const msg: string = err.message.trim();
      if (name.length > 0 && msg.length > 0) {
        return `${name}: ${msg}`;
      }
      if (msg.length > 0) {
        return msg;
      }
      if (name.length > 0) {
        return name;
      }
    }
    const bErr: BusinessError = err as BusinessError;
    const hasCode: boolean = typeof bErr.code === 'number';
    const hasMsg: boolean = typeof bErr.message === 'string' && bErr.message.trim().length > 0;
    if (hasCode && hasMsg) {
      return `code=${bErr.code} ${bErr.message.trim()}`;
    }
    if (hasCode) {
      return `code=${bErr.code}`;
    }
    if (hasMsg) {
      return bErr.message.trim();
    }
    try {
      return String(err);
    } catch (_strErr) {
      return 'error';
    }
  }

  private static redactBounded(rawText: string): string {
    const clipped: string = rawText.length > MAX_SAFE_DETAIL_CHARS * 4
      ? rawText.slice(0, MAX_SAFE_DETAIL_CHARS * 4)
      : rawText;
    try {
      const redacted: string = BusinessNativeBridge.redactLogText(clipped);
      if (redacted.length > MAX_SAFE_DETAIL_CHARS) {
        return `${redacted.slice(0, MAX_SAFE_DETAIL_CHARS)}...`;
      }
      return redacted;
    } catch (_redactErr) {
      return '<redaction-unavailable>';
    }
  }

  private static emitDebug(tag: string, op: string, detail: string): void {
    try {
      if (detail.length > 0) {
        hilog.debug(CohavoraLogger.DOMAIN, tag, '%{public}s: %{public}s', op, detail);
      } else {
        hilog.debug(CohavoraLogger.DOMAIN, tag, '%{public}s', op);
      }
    } catch (_hilogErr) {
    }
  }

  private static emitInfo(tag: string, op: string, detail: string): void {
    try {
      if (detail.length > 0) {
        hilog.info(CohavoraLogger.DOMAIN, tag, '%{public}s: %{public}s', op, detail);
      } else {
        hilog.info(CohavoraLogger.DOMAIN, tag, '%{public}s', op);
      }
    } catch (_hilogErr) {
    }
  }

  private static emitWarn(tag: string, op: string, detail: string): void {
    try {
      if (detail.length > 0) {
        hilog.warn(CohavoraLogger.DOMAIN, tag, '%{public}s: %{public}s', op, detail);
      } else {
        hilog.warn(CohavoraLogger.DOMAIN, tag, '%{public}s', op);
      }
    } catch (_hilogErr) {
    }
  }

  private static emitError(tag: string, op: string, detail: string): void {
    try {
      if (detail.length > 0) {
        hilog.error(CohavoraLogger.DOMAIN, tag, '%{public}s: %{public}s', op, detail);
      } else {
        hilog.error(CohavoraLogger.DOMAIN, tag, '%{public}s', op);
      }
    } catch (_hilogErr) {
    }
  }
}
