// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

@Concurrent
export function buildWavFileTask(chunks: Array<ArrayBuffer>, totalPcmBytes: number): ArrayBuffer {
  const sampleRateHz: number = 16000;
  const channels: number = 1;
  const buffer: ArrayBuffer = new ArrayBuffer(44 + totalPcmBytes);
  const view: DataView = new DataView(buffer);
  const outBytes: Uint8Array = new Uint8Array(buffer);

  const riff: string = 'RIFF';
  for (let i: number = 0; i < riff.length; i++) {
    view.setUint8(i, riff.charCodeAt(i));
  }
  view.setUint32(4, 36 + totalPcmBytes, true);
  const waveFmt: string = 'WAVEfmt ';
  for (let i: number = 0; i < waveFmt.length; i++) {
    view.setUint8(8 + i, waveFmt.charCodeAt(i));
  }
  view.setUint32(16, 16, true);
  view.setUint16(20, 1, true);
  view.setUint16(22, channels, true);
  view.setUint32(24, sampleRateHz, true);
  view.setUint32(28, sampleRateHz * channels * 2, true);
  view.setUint16(32, channels * 2, true);
  view.setUint16(34, 16, true);
  const dataHeader: string = 'data';
  for (let i: number = 0; i < dataHeader.length; i++) {
    view.setUint8(36 + i, dataHeader.charCodeAt(i));
  }
  view.setUint32(40, totalPcmBytes, true);

  let offset: number = 44;
  for (let i: number = 0; i < chunks.length; i++) {
    const chunkBytes: Uint8Array = new Uint8Array(chunks[i]);
    if (offset + chunkBytes.byteLength <= buffer.byteLength) {
      outBytes.set(chunkBytes, offset);
      offset += chunkBytes.byteLength;
    }
  }
  return buffer;
}
