// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { fileIo } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { JSON, util } from '@kit.ArkTS';
import { SafeLogRedactor } from 'core_network';

export interface CrashEvidenceRecord {
  recordedAtMs: number;
  category: string;
  summary: string;
  details: string;
}

export class CrashEvidenceStore {
  private readonly dirPath: string;
  private readonly filePath: string;
  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  constructor(context: common.Context) {
    this.dirPath = `${context.filesDir}/diagnostics`;
    this.filePath = `${this.dirPath}/crash_evidence.json`;
  }

  public record(category: string, summary: string, details: string): void {
    try {
      fileIo.mkdirSync(this.dirPath, true);
    } catch (_) {
      // Directory may already exist.
    }
    const existing: Array<CrashEvidenceRecord> = this.loadRecent();
    const nextRecord: CrashEvidenceRecord = {
      recordedAtMs: Date.now(),
      category: category,
      summary: SafeLogRedactor.redactText(summary),
      details: SafeLogRedactor.redactText(details)
    };
    existing.unshift(nextRecord);
    if (existing.length > 20) {
      existing.length = 20;
    }
    const payload: Uint8Array = this.encoder.encodeInto(JSON.stringify(existing));
    const outBuf: ArrayBuffer = new ArrayBuffer(payload.byteLength);
    new Uint8Array(outBuf).set(payload);
    try {
      const file: fileIo.File = fileIo.openSync(
        this.filePath,
        fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
      );
      try {
        fileIo.writeSync(file.fd, outBuf);
      } finally {
        fileIo.closeSync(file);
      }
    } catch (_) {
      // Ignore diagnostics disk write failure.
    }
  }

  public loadRecent(): Array<CrashEvidenceRecord> {
    try {
      const exists: boolean = fileIo.accessSync(this.filePath);
      if (!exists) {
        return [];
      }
      const stat: fileIo.Stat = fileIo.statSync(this.filePath);
      if (stat.size <= 0 || stat.size > 512 * 1024) {
        return [];
      }
      const file: fileIo.File = fileIo.openSync(this.filePath, fileIo.OpenMode.READ_ONLY);
      try {
        const buf: ArrayBuffer = new ArrayBuffer(stat.size);
        const bytesRead: number = fileIo.readSync(file.fd, buf);
        const text: string = this.decoder.decodeToString(new Uint8Array(buf, 0, bytesRead));
        const parsed: Object | null = JSON.parse(text);
        if (Array.isArray(parsed)) {
          return parsed as Array<CrashEvidenceRecord>;
        }
        return [];
      } finally {
        fileIo.closeSync(file);
      }
    } catch (_) {
      return [];
    }
  }

  public clear(): void {
    try {
      if (fileIo.accessSync(this.filePath)) {
        fileIo.unlinkSync(this.filePath);
      }
    } catch (_) {
      // Ignore cleanup failure.
    }
  }
}
