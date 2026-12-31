// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { util } from '@kit.ArkTS';
import { fileIo } from '@kit.CoreFileKit';
import { KernelNativeBridge } from 'core_kernel';

const POINTER_FILE: string = 'active_theme.ptr';
const STALE_RESULT: Array<string> = ['0', 'STALE_REQUEST', '', '', '0', '0', '-1'];
const WRITE_CHUNK_BYTES: number = 262144;

export class CustomThemePersistence {
  private fileSeq: number = 0;
  private static persistChain: Promise<void> = Promise.resolve();

  private enqueuePersist<T>(op: () => Promise<T>): Promise<T> {
    const run: Promise<T> = CustomThemePersistence.persistChain.then(op, op);
    CustomThemePersistence.persistChain = run.then(
      (): void => {
      },
      (): void => {
      }
    );
    return run;
  }

  public encodeUtf8Bytes(text: string): Uint8Array {
    const encoder: util.TextEncoder = util.TextEncoder.create('utf-8');
    return encoder.encodeInto(text);
  }

  public decodeUtf8Bytes(bytes: Uint8Array): string {
    return new util.TextDecoder('utf-8').decodeToString(bytes);
  }

  public async deleteFileQuietlyAsync(path: string): Promise<void> {
    try {
      if (await fileIo.access(path)) {
        await fileIo.unlink(path);
      }
    } catch (_) {
    }
  }

  public async sweepOldThemeFilesAsync(dir: string, keepFileName: string | null): Promise<void> {
    try {
      const names: Array<string> = fileIo.listFileSync(dir);
      for (let i: number = 0; i < names.length; i++) {
        const n: string = names[i];
        if (n === POINTER_FILE || (keepFileName !== null && n === keepFileName)) {
          continue;
        }
        if (
          n.startsWith('theme_') ||
          n === 'custom_theme.cohatheme' ||
          n === 'custom_theme.share' ||
          n === 'active_source.txt' ||
          n.endsWith('.tmp') ||
          n.endsWith('.bak')
        ) {
          await this.deleteFileQuietlyAsync(`${dir}/${n}`);
        }
      }
    } catch (_) {
    }
  }

  public async writeAtomicBytesAsync(
    dir: string,
    fileName: string,
    bytes: Uint8Array
  ): Promise<boolean> {
    const targetPath: string = `${dir}/${fileName}`;
    const tmpPath: string = `${targetPath}.tmp`;
    const bakPath: string = `${targetPath}.bak`;
    try {
      const file: fileIo.File = await fileIo.open(
        tmpPath,
        fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
      );
      let writtenTotal: number = 0;
      try {
        while (writtenTotal < bytes.byteLength) {
          const end: number = Math.min(bytes.byteLength, writtenTotal + WRITE_CHUNK_BYTES);
          const chunkLen: number = end - writtenTotal;
          const slice: ArrayBuffer = new ArrayBuffer(chunkLen);
          new Uint8Array(slice).set(bytes.subarray(writtenTotal, end));
          const n: number = await fileIo.write(file.fd, slice);
          if (n <= 0) {
            break;
          }
          writtenTotal += n;
        }
        await fileIo.fsync(file.fd);
      } finally {
        await fileIo.close(file);
      }
      if (writtenTotal !== bytes.byteLength) {
        await this.deleteFileQuietlyAsync(tmpPath);
        return false;
      }
      const tmpStat: fileIo.Stat = await fileIo.stat(tmpPath);
      if (tmpStat.size !== bytes.byteLength) {
        await this.deleteFileQuietlyAsync(tmpPath);
        return false;
      }
      let hadTarget: boolean = false;
      try {
        hadTarget = await fileIo.access(targetPath);
      } catch (_) {
        hadTarget = false;
      }
      try {
        await fileIo.rename(tmpPath, targetPath);
        return true;
      } catch (_) {
        await this.deleteFileQuietlyAsync(bakPath);
        if (hadTarget) {
          await fileIo.rename(targetPath, bakPath);
        }
        try {
          await fileIo.rename(tmpPath, targetPath);
          if (hadTarget) {
            await this.deleteFileQuietlyAsync(bakPath);
          }
          return true;
        } catch (_renameErr) {
          if (hadTarget) {
            try {
              await fileIo.rename(bakPath, targetPath);
            } catch (_) {
            }
          }
          await this.deleteFileQuietlyAsync(tmpPath);
          return false;
        }
      }
    } catch (_) {
      await this.deleteFileQuietlyAsync(tmpPath);
      return false;
    }
  }

  public async readPreviousPointerAsync(dir: string): Promise<Uint8Array | null> {
    const ptrPath: string = `${dir}/${POINTER_FILE}`;
    try {
      if (!(await fileIo.access(ptrPath))) {
        return null;
      }
      const text: string = await fileIo.readText(ptrPath);
      return this.encodeUtf8Bytes(text);
    } catch (_) {
      return null;
    }
  }

  public async readAllBytesFromFileAsync(file: fileIo.File, size: number): Promise<Uint8Array | null> {
    const out: Uint8Array = new Uint8Array(size);
    const chunkBuf: ArrayBuffer = new ArrayBuffer(Math.min(WRITE_CHUNK_BYTES, size));
    let totalRead: number = 0;
    while (totalRead < size) {
      const want: number = Math.min(WRITE_CHUNK_BYTES, size - totalRead);
      const n: number = await fileIo.read(file.fd, chunkBuf, { offset: totalRead, length: want });
      if (n <= 0) {
        break;
      }
      out.set(new Uint8Array(chunkBuf, 0, n), totalRead);
      totalRead += n;
    }
    return totalRead === size ? out : null;
  }

  private async rollbackPointerAsync(dir: string, prevPtr: Uint8Array | null): Promise<void> {
    if (prevPtr !== null) {
      await this.writeAtomicBytesAsync(dir, POINTER_FILE, prevPtr);
    } else {
      await this.deleteFileQuietlyAsync(`${dir}/${POINTER_FILE}`);
    }
  }

  public commitVersionedThemeAsync(
    dir: string,
    kind: string,
    payload: Uint8Array,
    reqSeq: number,
    getCurrentSeq: () => number
  ): Promise<Array<string> | null> {
    return this.enqueuePersist<Array<string> | null>(async (): Promise<Array<string> | null> => {
      if (reqSeq !== getCurrentSeq()) {
        return STALE_RESULT.slice();
      }
      this.fileSeq += 1;
      const ext: string = kind === 'share' ? 'share' : 'cohatheme';
      const candidateName: string = `theme_${Date.now()}_${this.fileSeq}.${ext}`;
      const candidatePath: string = `${dir}/${candidateName}`;
      if (!(await this.writeAtomicBytesAsync(dir, candidateName, payload))) {
        await this.deleteFileQuietlyAsync(candidatePath);
        return null;
      }
      if (reqSeq !== getCurrentSeq()) {
        await this.deleteFileQuietlyAsync(candidatePath);
        return STALE_RESULT.slice();
      }
      const prevPtr: Uint8Array | null = await this.readPreviousPointerAsync(dir);
      const ptrBytes: Uint8Array = this.encodeUtf8Bytes(`${kind}:${candidateName}`);
      if (!(await this.writeAtomicBytesAsync(dir, POINTER_FILE, ptrBytes))) {
        await this.deleteFileQuietlyAsync(candidatePath);
        return null;
      }
      if (reqSeq !== getCurrentSeq()) {
        await this.rollbackPointerAsync(dir, prevPtr);
        await this.deleteFileQuietlyAsync(candidatePath);
        return STALE_RESULT.slice();
      }
      const res: Array<string> = kind === 'share'
        ? KernelNativeBridge.setCustomThemeShareCode(0, this.decodeUtf8Bytes(payload))
        : KernelNativeBridge.setCustomThemeZip(0, payload);
      if (res[0] !== '1') {
        await this.rollbackPointerAsync(dir, prevPtr);
        await this.deleteFileQuietlyAsync(candidatePath);
        return res;
      }
      if (reqSeq !== getCurrentSeq()) {
        await this.rollbackPointerAsync(dir, prevPtr);
        await this.deleteFileQuietlyAsync(candidatePath);
        return STALE_RESULT.slice();
      }
      await this.sweepOldThemeFilesAsync(dir, candidateName);
      return res;
    });
  }

  public clearPersistedThemeAsync(
    dir: string,
    reqSeq: number,
    getCurrentSeq: () => number,
    onCommit: () => void
  ): Promise<boolean> {
    return this.enqueuePersist<boolean>(async (): Promise<boolean> => {
      if (reqSeq !== getCurrentSeq()) {
        return false;
      }
      const previous = await this.readPreviousPointerAsync(dir);
      if (reqSeq !== getCurrentSeq()) return false;
      if (!await this.writeAtomicBytesAsync(dir, POINTER_FILE, this.encodeUtf8Bytes('none'))) return false;
      if (reqSeq !== getCurrentSeq()) {
        await this.rollbackPointerAsync(dir, previous);
        return false;
      }
      // Publish the tombstone before yielding to cleanup or a later selection.
      try {
        onCommit();
      } catch (_) {
        await this.rollbackPointerAsync(dir, previous);
        return false;
      }
      await this.sweepOldThemeFilesAsync(dir, null);
      return true;
    });
  }
}
