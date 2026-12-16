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
  private static readonly refSeedA: number =
    ((Date.now() ^ Math.floor(Math.random() * 0x100000000)) >>> 0) || 0x9e3779b1;
  private static readonly refSeedB: number =
    ((Math.floor(Math.random() * 0x100000000) ^ 0x85ebca6b) >>> 0) || 0xc2b2ae35;

  public static ref(value: string): string {
    if (value.length === 0) {
      return 'none';
    }
    let h1: number = (0x811c9dc5 ^ CohavoraLogger.refSeedA) >>> 0;
    let h2: number = (0x01000193 ^ CohavoraLogger.refSeedB) >>> 0;
    for (let i: number = 0; i < value.length; i++) {
      const code: number = value.charCodeAt(i);
      h1 ^= code & 0xFF;
      h1 = Math.imul(h1, 0x01000193) >>> 0;
      h2 ^= ((code >>> 8) & 0xFF) ^ (code & 0xFF) ^ (i & 0xFF);
      h2 = Math.imul(h2, 0x85ebca6b) >>> 0;
    }
    h1 ^= h2 >>> 16;
    h1 = Math.imul(h1, 0x7feb352d) >>> 0;
    h2 ^= h1 >>> 15;
    h2 = Math.imul(h2, 0x846ca68b) >>> 0;
    const p1: string = h1.toString(16).padStart(8, '0');
    const p2: string = h2.toString(16).padStart(8, '0');
    return `r${p1}${p2}`;
  }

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
