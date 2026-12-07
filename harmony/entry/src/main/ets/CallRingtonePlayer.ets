// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { fileIo as fs } from '@kit.CoreFileKit';
import { audio } from '@kit.AudioKit';
import { media } from '@kit.MediaKit';
import { vibrator } from '@kit.SensorServiceKit';

/**
 * Generates a deterministic pleasant dual-tone PCM ringtone WAV in app filesDir and
 * loops it via AVPlayer with STREAM_USAGE_RINGTONE + SensorServiceKit vibration on ringing.
 */
export class CallRingtonePlayer {
  private readonly context: common.Context;
  private player: media.AVPlayer | null = null;
  private openedFd: fs.File | null = null;
  private playing: boolean = false;
  private generation: number = 0;
  private wavReadyPath: string = '';
  private vibrateTimerId: number = -1;

  constructor(context: common.Context) {
    this.context = context;
  }

  private async ensureRingtoneWavAsync(): Promise<string> {
    if (this.wavReadyPath.length > 0) {
      try {
        if (await fs.access(this.wavReadyPath)) {
          return this.wavReadyPath;
        }
      } catch (_accErr) {
      }
    }
    const targetPath: string = `${this.context.filesDir}/cohavora_ringtone.wav`;
    try {
      const sampleRate: number = 16000;
      const numSamples: number = sampleRate * 2; // 2.0s cycle (0.8s chime + 1.2s silence)
      const dataSize: number = numSamples * 2;
      const totalSize: number = 44 + dataSize;
      const buffer: ArrayBuffer = new ArrayBuffer(totalSize);
      const view: DataView = new DataView(buffer);

      // RIFF header
      view.setUint32(0, 0x52494646, false);
      view.setUint32(4, 36 + dataSize, true);
      view.setUint32(8, 0x57415645, false);
      // fmt chunk
      view.setUint32(12, 0x666D7420, false);
      view.setUint32(16, 16, true);
      view.setUint16(20, 1, true);
      view.setUint16(22, 1, true);
      view.setUint32(24, sampleRate, true);
      view.setUint32(28, sampleRate * 2, true);
      view.setUint16(32, 2, true);
      view.setUint16(34, 16, true);
      // data chunk
      view.setUint32(36, 0x64617461, false);
      view.setUint32(40, dataSize, true);

      for (let i: number = 0; i < numSamples; i++) {
        const t: number = i / sampleRate;
        let amp: number = 0;
        if (t < 0.35) {
          const env: number = Math.sin((t / 0.35) * Math.PI);
          amp = env * 0.25 * (Math.sin(2 * Math.PI * 523.25 * t) + 0.6 * Math.sin(2 * Math.PI * 659.25 * t));
        } else if (t >= 0.45 && t < 0.85) {
          const localT: number = t - 0.45;
          const env: number = Math.sin((localT / 0.40) * Math.PI);
          amp = env * 0.28 * (Math.sin(2 * Math.PI * 659.25 * localT) + 0.6 * Math.sin(2 * Math.PI * 783.99 * localT));
        }
        const pcm: number = Math.max(-32767, Math.min(32767, Math.round(amp * 32767)));
        view.setInt16(44 + i * 2, pcm, true);
      }

      const file: fs.File = await fs.open(
        targetPath,
        fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC
      );
      try {
        await fs.write(file.fd, buffer);
      } finally {
        await fs.close(file);
      }
      this.wavReadyPath = targetPath;
      return targetPath;
    } catch (_err) {
      return '';
    }
  }

  public isPlaying(): boolean {
    return this.playing;
  }

  private triggerSingleVibration(): void {
    try {
      vibrator.startVibration(
        { type: 'time', duration: 600 },
        { id: 0, usage: 'ring' }
      ).catch((_vErr: Object) => {});
    } catch (_err) {
    }
  }

  private startVibrateLoop(): void {
    this.stopVibrateLoop();
    this.triggerSingleVibration();
    this.vibrateTimerId = setInterval(() => {
      if (!this.playing) {
        this.stopVibrateLoop();
        return;
      }
      this.triggerSingleVibration();
    }, 2000);
  }

  private stopVibrateLoop(): void {
    if (this.vibrateTimerId >= 0) {
      clearInterval(this.vibrateTimerId);
      this.vibrateTimerId = -1;
    }
    try {
      vibrator.stopVibration().catch((_err: Object) => {});
    } catch (_syncErr) {
    }
  }

  public async start(): Promise<void> {
    if (this.playing) {
      return;
    }
    const gen: number = ++this.generation;
    this.playing = true;
    this.startVibrateLoop();
    const wavPath: string = await this.ensureRingtoneWavAsync();
    if (!this.playing || gen !== this.generation || wavPath.length === 0) {
      return;
    }
    let localPlayer: media.AVPlayer | null = null;
    let localFile: fs.File | null = null;
    try {
      localPlayer = await media.createAVPlayer();
      if (!this.playing || gen !== this.generation) {
        await localPlayer.release().catch(() => {});
        return;
      }
      localFile = await fs.open(wavPath, fs.OpenMode.READ_ONLY);
      if (!this.playing || gen !== this.generation) {
        await fs.close(localFile).catch(() => {});
        await localPlayer.release().catch(() => {});
        return;
      }
      const stat = await fs.stat(wavPath);
      if (!this.playing || gen !== this.generation) {
        await fs.close(localFile).catch(() => {});
        await localPlayer.release().catch(() => {});
        return;
      }

      this.player = localPlayer;
      this.openedFd = localFile;
      const boundPlayer: media.AVPlayer = localPlayer;

      boundPlayer.on('stateChange', async (state: string) => {
        if (!this.playing || gen !== this.generation || this.player !== boundPlayer) {
          return;
        }
        try {
          if (state === 'initialized') {
            const rendererInfo: audio.AudioRendererInfo = {
              usage: audio.StreamUsage.STREAM_USAGE_RINGTONE,
              rendererFlags: 0
            };
            boundPlayer.audioRendererInfo = rendererInfo;
            await boundPlayer.prepare();
          } else if (state === 'prepared') {
            if (!this.playing || gen !== this.generation || this.player !== boundPlayer) {
              return;
            }
            boundPlayer.loop = true;
            await boundPlayer.play();
          }
        } catch (_err) {
        }
      });

      boundPlayer.on('error', () => {
        if (gen === this.generation) {
          this.stop().catch(() => {});
        }
      });

      boundPlayer.fdSrc = {
        fd: localFile.fd,
        offset: 0,
        length: stat.size
      };
    } catch (_err) {
      if (localFile !== null && this.openedFd !== localFile) {
        await fs.close(localFile).catch(() => {});
      }
      if (localPlayer !== null && this.player !== localPlayer) {
        await localPlayer.release().catch(() => {});
      }
      if (gen === this.generation) {
        await this.stop();
      }
    }
  }

  public async stop(): Promise<void> {
    this.generation += 1;
    this.playing = false;
    this.stopVibrateLoop();
    const p: media.AVPlayer | null = this.player;
    this.player = null;
    if (p !== null) {
      try {
        p.off('stateChange');
        p.off('error');
      } catch (_offErr) {
      }
      try {
        await p.stop();
      } catch (_e1) {
      }
      try {
        await p.release();
      } catch (_e2) {
      }
    }
    const fdFile: fs.File | null = this.openedFd;
    this.openedFd = null;
    if (fdFile !== null) {
      try {
        await fs.close(fdFile);
      } catch (_e3) {
      }
    }
  }
}
