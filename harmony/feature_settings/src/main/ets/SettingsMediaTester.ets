// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { abilityAccessCtrl, bundleManager, common, Permissions } from '@kit.AbilityKit';
import { display } from '@kit.ArkUI';
import { audio } from '@kit.AudioKit';
import { deviceInfo } from '@kit.BasicServicesKit';
import { camera } from '@kit.CameraKit';
import { AudioRouteKind, resolveOhosDefaultOutputDevice } from 'core_media';

export class SettingsMediaTester {
  private micCapturer: audio.AudioCapturer | null = null;
  private micRunning: boolean = false;

  private speakerRenderer: audio.AudioRenderer | null = null;
  private speakerRunning: boolean = false;
  private speakerSampleCursor: number = 0;
  private speakerFinishDispatched: boolean = false;

  private loopbackRunning: boolean = false;
  private loopbackCapturer: audio.AudioCapturer | null = null;
  private loopbackRenderer: audio.AudioRenderer | null = null;
  private loopbackBuffer: Int16Array = new Int16Array(0);
  private loopbackWriteCount: number = 0;
  private loopbackPlayCount: number = 0;
  private loopbackStopTimerId: number = -1;

  private camInput: camera.CameraInput | null = null;
  private camPreview: camera.PreviewOutput | null = null;
  private camSession: camera.VideoSession | null = null;

  public async ensurePermission(
    context: common.Context,
    permissionName: Permissions
  ): Promise<boolean> {
    try {
      const appInfo: bundleManager.ApplicationInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      ).appInfo;
      const atManager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const status: abilityAccessCtrl.GrantStatus = atManager.checkAccessTokenSync(
        appInfo.accessTokenId,
        permissionName
      );
      if (status === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) {
        return true;
      }
      const reqResult = await atManager.requestPermissionsFromUser(
        context as common.UIAbilityContext,
        [permissionName]
      );
      return reqResult.authResults.length > 0 && reqResult.authResults[0] === 0;
    } catch (_) {
      return false;
    }
  }

  public async startMicLevelTest(
    context: common.Context,
    onLevel: (normalized: number) => void,
    onError: (msg: string) => void
  ): Promise<boolean> {
    await this.stopMicLevelTest();
    const granted: boolean = await this.ensurePermission(context, 'ohos.permission.MICROPHONE');
    if (!granted) {
      onError('Microphone permission denied');
      return false;
    }
    try {
      const capturer: audio.AudioCapturer = await audio.createAudioCapturer({
        streamInfo: {
          samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_48000,
          channels: audio.AudioChannel.CHANNEL_1,
          sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
          encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
        },
        capturerInfo: {
          source: audio.SourceType.SOURCE_TYPE_VOICE_COMMUNICATION,
          capturerFlags: 0
        }
      });
      this.micCapturer = capturer;
      this.micRunning = true;
      capturer.on('readData', (buf: ArrayBuffer) => {
        if (!this.micRunning || buf.byteLength < 2) {
          return;
        }
        const samples: Int16Array = new Int16Array(buf);
        let sumSq: number = 0;
        const step: number = Math.max(1, Math.floor(samples.length / 120));
        let count: number = 0;
        for (let i: number = 0; i < samples.length; i += step) {
          const norm: number = samples[i] / 32768.0;
          sumSq += norm * norm;
          count += 1;
        }
        const rms: number = count > 0 ? Math.sqrt(sumSq / count) : 0;
        const boosted: number = Math.min(1.0, Math.max(0.0, rms * 3.5));
        onLevel(boosted);
      });
      await capturer.start();
      return true;
    } catch (_) {
      this.micRunning = false;
      this.micCapturer = null;
      onError('AudioCapturer unavailable on this device');
      return false;
    }
  }

  public async stopMicLevelTest(): Promise<void> {
    this.micRunning = false;
    const cap: audio.AudioCapturer | null = this.micCapturer;
    this.micCapturer = null;
    if (cap !== null) {
      try {
        await cap.stop();
        await cap.release();
      } catch (_) {}
    }
  }

  private deviceSupportsEarpiece(): boolean {
    try {
      const routing: audio.AudioRoutingManager = audio.getAudioManager().getRoutingManager();
      const descriptors: audio.AudioDeviceDescriptors =
        routing.getAvailableDevices(audio.DeviceUsage.CALL_OUTPUT_DEVICES);
      for (let i: number = 0; i < descriptors.length; i++) {
        if (descriptors[i].deviceType === audio.DeviceType.EARPIECE) {
          return true;
        }
      }
      return false;
    } catch (_) {
      const dtype: string = deviceInfo.deviceType;
      return dtype !== 'tablet' && dtype !== '2in1' && dtype !== 'pc' && dtype !== 'tv';
    }
  }

  private async applyRendererOutputDevice(
    renderer: audio.AudioRenderer,
    route: AudioRouteKind,
    preferSpeakerDefault: boolean
  ): Promise<void> {
    const targetDevice: audio.DeviceType = resolveOhosDefaultOutputDevice(
      route,
      preferSpeakerDefault,
      this.deviceSupportsEarpiece()
    );
    try {
      await renderer.setDefaultOutputDevice(targetDevice);
    } catch (_) {}
  }

  public async startSpeakerToneTest(
    onFinished: () => void,
    onError: (msg: string) => void,
    route: AudioRouteKind = AudioRouteKind.SYSTEM_DEFAULT,
    preferSpeakerDefault: boolean = true
  ): Promise<boolean> {
    await this.stopSpeakerToneTest();
    try {
      const renderer: audio.AudioRenderer = await audio.createAudioRenderer({
        streamInfo: {
          samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_48000,
          channels: audio.AudioChannel.CHANNEL_1,
          sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
          encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
        },
        rendererInfo: {
          usage: audio.StreamUsage.STREAM_USAGE_VOICE_COMMUNICATION,
          rendererFlags: 0
        }
      });
      this.speakerRenderer = renderer;
      this.speakerRunning = true;
      this.speakerSampleCursor = 0;
      this.speakerFinishDispatched = false;

      // Play a gentle 1.0s 440Hz -> 660Hz dual-tone PCM16 chime via pull callback.
      renderer.on('writeData', (buffer: ArrayBuffer): audio.AudioDataCallbackResult => {
        const sampleRate: number = 48000;
        const totalSamples: number = 48000;
        const switchSample: number = 23040;
        const fadeSamples: number = 1920;
        const sampleCount: number = Math.floor(buffer.byteLength / 2);
        const view: DataView = new DataView(buffer);

        for (let i: number = 0; i < sampleCount; i++) {
          const sampleIdx: number = this.speakerSampleCursor;
          if (!this.speakerRunning || sampleIdx >= totalSamples) {
            view.setInt16(i * 2, 0, true);
          } else {
            const freq: number = sampleIdx < switchSample ? 440.0 : 660.0;
            const t: number = sampleIdx / sampleRate;
            const remain: number = totalSamples - sampleIdx;
            const env: number = remain <= fadeSamples ? Math.max(0, remain / fadeSamples) : 1;
            const val: number = Math.round(Math.sin(2.0 * Math.PI * freq * t) * 7000 * env);
            view.setInt16(i * 2, val, true);
            this.speakerSampleCursor = sampleIdx + 1;
          }
        }

        if (this.speakerRunning && this.speakerSampleCursor >= totalSamples && !this.speakerFinishDispatched) {
          this.speakerFinishDispatched = true;
          Promise.resolve().then(async () => {
            if (this.speakerRenderer === renderer) {
              await this.stopSpeakerToneTest();
              onFinished();
            }
          }).catch(() => {
            if (this.speakerRunning) {
              onError('Speaker test failed');
            }
          });
        }
        return audio.AudioDataCallbackResult.VALID;
      });

      await this.applyRendererOutputDevice(renderer, route, preferSpeakerDefault);
      await renderer.start();
      return true;
    } catch (_) {
      this.speakerRunning = false;
      this.speakerRenderer = null;
      onError('AudioRenderer unavailable on this device');
      return false;
    }
  }

  public async stopSpeakerToneTest(): Promise<void> {
    this.speakerRunning = false;
    this.speakerSampleCursor = 0;
    const ren: audio.AudioRenderer | null = this.speakerRenderer;
    this.speakerRenderer = null;
    if (ren !== null) {
      try {
        ren.off('writeData');
      } catch (_) {}
      try {
        await ren.stop();
        await ren.release();
      } catch (_) {}
    }
  }

  public async startLocalCameraPreview(
    context: common.Context,
    surfaceId: string,
    frontCamera: boolean
  ): Promise<boolean> {
    await this.stopLocalCameraPreview();
    if (surfaceId.length === 0) {
      return false;
    }
    const granted: boolean = await this.ensurePermission(context, 'ohos.permission.CAMERA');
    if (!granted) {
      return false;
    }
    try {
      const mgr: camera.CameraManager = camera.getCameraManager(context);
      const devices: Array<camera.CameraDevice> = mgr.getSupportedCameras();
      if (devices.length === 0) {
        return false;
      }
      const targetPos: camera.CameraPosition = frontCamera
        ? camera.CameraPosition.CAMERA_POSITION_FRONT
        : camera.CameraPosition.CAMERA_POSITION_BACK;
      let chosen: camera.CameraDevice = devices[0];
      for (let i: number = 0; i < devices.length; i++) {
        if (devices[i].cameraPosition === targetPos) {
          chosen = devices[i];
          break;
        }
      }
      const cap: camera.CameraOutputCapability = mgr.getSupportedOutputCapability(
        chosen,
        camera.SceneMode.NORMAL_VIDEO
      );
      if (cap.previewProfiles.length === 0) {
        return false;
      }
      const profile: camera.Profile = cap.previewProfiles[0];
      const input: camera.CameraInput = mgr.createCameraInput(chosen);
      this.camInput = input;
      await input.open();

      const preview: camera.PreviewOutput = mgr.createPreviewOutput(profile, surfaceId);
      this.camPreview = preview;

      const session: camera.VideoSession = mgr.createSession<camera.VideoSession>(camera.SceneMode.NORMAL_VIDEO);
      this.camSession = session;
      session.beginConfig();
      if (session.canAddInput(input)) {
        session.addInput(input);
      } else {
        throw new Error('Preview VideoSession cannot add input');
      }
      if (session.canAddOutput(preview)) {
        if (deviceInfo.sdkApiVersion >= 23) {
          try {
            preview.enableBandwidthCompression(true);
          } catch (_) {}
        }
        session.addOutput(preview);
      } else {
        throw new Error('Preview VideoSession cannot add preview output');
      }
      await session.commitConfig();
      try {
        const rot: number = display.getDefaultDisplaySync().rotation;
        const dispRotDeg: number = rot === 1 ? 90 : (rot === 2 ? 180 : (rot === 3 ? 270 : 0));
        const previewRot: camera.ImageRotation = preview.getPreviewRotation(dispRotDeg);
        preview.setPreviewRotation(previewRot, false);
      } catch (_) {}
      await session.start();
      return true;
    } catch (_) {
      await this.stopLocalCameraPreview();
      return false;
    }
  }

  public async stopLocalCameraPreview(): Promise<void> {
    const session: camera.VideoSession | null = this.camSession;
    this.camSession = null;
    if (session !== null) {
      try {
        await session.stop();
        await session.release();
      } catch (_) {}
    }
    const preview: camera.PreviewOutput | null = this.camPreview;
    this.camPreview = null;
    if (preview !== null) {
      try {
        await preview.release();
      } catch (_) {}
    }
    const input: camera.CameraInput | null = this.camInput;
    this.camInput = null;
    if (input !== null) {
      try {
        await input.close();
      } catch (_) {}
    }
  }

  public async startMicLoopbackTest(
    context: common.Context,
    onLevel: (normalized: number) => void,
    onPhaseChanged: (phase: 'recording' | 'playing' | 'done') => void,
    onError: (msg: string) => void,
    route: AudioRouteKind = AudioRouteKind.SYSTEM_DEFAULT,
    preferSpeakerDefault: boolean = true
  ): Promise<boolean> {
    await this.stopMicLoopbackTest();
    const granted: boolean = await this.ensurePermission(context, 'ohos.permission.MICROPHONE');
    if (!granted) {
      onError('Microphone permission denied');
      return false;
    }
    const maxSamples: number = 48000 * 3;
    this.loopbackBuffer = new Int16Array(maxSamples);
    this.loopbackWriteCount = 0;
    this.loopbackPlayCount = 0;
    this.loopbackRunning = true;
    onPhaseChanged('recording');
    try {
      const cap: audio.AudioCapturer = await audio.createAudioCapturer({
        streamInfo: {
          samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_48000,
          channels: audio.AudioChannel.CHANNEL_1,
          sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
          encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
        },
        capturerInfo: {
          source: audio.SourceType.SOURCE_TYPE_VOICE_COMMUNICATION,
          capturerFlags: 0
        }
      });
      this.loopbackCapturer = cap;
      cap.on('readData', (buf: ArrayBuffer) => {
        if (!this.loopbackRunning || buf.byteLength < 2) {
          return;
        }
        const chunk: Int16Array = new Int16Array(buf);
        let sumSq: number = 0;
        const copyLen: number = Math.min(chunk.length, maxSamples - this.loopbackWriteCount);
        for (let i: number = 0; i < copyLen; i++) {
          const s: number = chunk[i];
          this.loopbackBuffer[this.loopbackWriteCount + i] = s;
          const norm: number = s / 32768.0;
          sumSq += norm * norm;
        }
        this.loopbackWriteCount += copyLen;
        if (copyLen > 0) {
          onLevel(Math.min(1.0, Math.sqrt(sumSq / copyLen) * 3.5));
        }
      });
      await cap.start();
      this.loopbackStopTimerId = setTimeout(() => {
        this.loopbackStopTimerId = -1;
        this.playCapturedLoopback(onPhaseChanged, onError, route, preferSpeakerDefault).catch(() => {});
      }, 3000);
      return true;
    } catch (_) {
      await this.stopMicLoopbackTest();
      onError('Audio loopback test unavailable on this device');
      return false;
    }
  }

  private async playCapturedLoopback(
    onPhaseChanged: (phase: 'recording' | 'playing' | 'done') => void,
    onError: (msg: string) => void,
    route: AudioRouteKind = AudioRouteKind.SYSTEM_DEFAULT,
    preferSpeakerDefault: boolean = true
  ): Promise<void> {
    if (!this.loopbackRunning) {
      return;
    }
    const cap: audio.AudioCapturer | null = this.loopbackCapturer;
    this.loopbackCapturer = null;
    if (cap !== null) {
      try {
        await cap.stop();
        await cap.release();
      } catch (_) {}
    }
    const recordedLen: number = this.loopbackWriteCount;
    if (recordedLen <= 0) {
      await this.stopMicLoopbackTest();
      onPhaseChanged('done');
      return;
    }
    onPhaseChanged('playing');
    try {
      const ren: audio.AudioRenderer = await audio.createAudioRenderer({
        streamInfo: {
          samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_48000,
          channels: audio.AudioChannel.CHANNEL_1,
          sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
          encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
        },
        rendererInfo: {
          usage: audio.StreamUsage.STREAM_USAGE_VOICE_COMMUNICATION,
          rendererFlags: 0
        }
      });
      this.loopbackRenderer = ren;
      let doneDispatched: boolean = false;
      ren.on('writeData', (buf: ArrayBuffer): audio.AudioDataCallbackResult => {
        const count: number = Math.floor(buf.byteLength / 2);
        const view: DataView = new DataView(buf);
        for (let i: number = 0; i < count; i++) {
          const idx: number = this.loopbackPlayCount;
          if (!this.loopbackRunning || idx >= recordedLen) {
            view.setInt16(i * 2, 0, true);
          } else {
            view.setInt16(i * 2, this.loopbackBuffer[idx], true);
            this.loopbackPlayCount = idx + 1;
          }
        }
        if (this.loopbackPlayCount >= recordedLen && !doneDispatched) {
          doneDispatched = true;
          Promise.resolve().then(async () => {
            await this.stopMicLoopbackTest();
            onPhaseChanged('done');
          }).catch(() => {});
        }
        return audio.AudioDataCallbackResult.VALID;
      });
      await this.applyRendererOutputDevice(ren, route, preferSpeakerDefault);
      await ren.start();
    } catch (_) {
      await this.stopMicLoopbackTest();
      onError('Loopback playback failed');
    }
  }

  public async stopMicLoopbackTest(): Promise<void> {
    this.loopbackRunning = false;
    if (this.loopbackStopTimerId >= 0) {
      clearTimeout(this.loopbackStopTimerId);
      this.loopbackStopTimerId = -1;
    }
    const cap: audio.AudioCapturer | null = this.loopbackCapturer;
    this.loopbackCapturer = null;
    if (cap !== null) {
      try {
        await cap.stop();
        await cap.release();
      } catch (_) {}
    }
    const ren: audio.AudioRenderer | null = this.loopbackRenderer;
    this.loopbackRenderer = null;
    if (ren !== null) {
      try {
        ren.off('writeData');
      } catch (_) {}
      try {
        await ren.stop();
        await ren.release();
      } catch (_) {}
    }
    this.loopbackBuffer = new Int16Array(0);
    this.loopbackWriteCount = 0;
    this.loopbackPlayCount = 0;
  }

  public async stopAll(): Promise<void> {
    await this.stopMicLevelTest();
    await this.stopMicLoopbackTest();
    await this.stopSpeakerToneTest();
    await this.stopLocalCameraPreview();
  }
}
