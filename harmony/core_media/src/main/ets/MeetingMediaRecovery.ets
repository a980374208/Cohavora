// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { CohavoraLogger, KernelNativeBridge } from 'core_kernel';
import { MeetingUiState } from 'core_model';
import { MEDIA_ACTION_RESUME_CAM, MEDIA_ACTION_RESUME_MIC, NativeMediaIntentDriver } from './NativeMediaIntentDriver';
import { SessionLifecycleTransitionSummary } from './NativeSessionLifecycleDriver';
import { OhosCameraCapturer } from './OhosCameraCapturer';

export interface RecoveryMedia {
  generation: number;
  room: number;
  driver: NativeMediaIntentDriver;
  state: MeetingUiState;
  audioSource: number;
  micCapture: number;
  micSid: string;
  camera: OhosCameraCapturer;
  retireMic: () => void;
  retireCamera: () => void;
}

export interface RecoveryApplication {
  microphone: boolean;
  camera: boolean;
}

/** Retains only identities of confirmed sources, never a copy of the user's intent.
 * The native tracks opt into mute-on-reconnect before publishing. The shared
 * lifecycle and media controllers decide if a particular source can resume. */
export class MeetingMediaRecovery {
  private readonly generation: number;
  private readonly room: number;
  private readonly driver: NativeMediaIntentDriver;
  private readonly audioSource: number;
  private readonly videoSource: number;

  constructor(media: RecoveryMedia) {
    this.generation = media.generation;
    this.room = media.room;
    this.driver = media.driver;
    const camera = media.camera;
    let accepted = false;
    try {
      const result = this.driver.onReconnectStarted(media.generation);
      accepted = result.status === 0 && result.accepted;
    } catch (err) {
      CohavoraLogger.warn('MeetingMediaRecovery', 'suspend', err as Object);
    }
    let keepMic = accepted && media.state.micEnabled && media.micCapture > 0 &&
      media.audioSource > 0 && media.micSid.length > 0;
    if (keepMic) {
      try {
        KernelNativeBridge.micCaptureSetMuted(media.micCapture, true);
      } catch (err) {
        keepMic = false;
        CohavoraLogger.warn('MeetingMediaRecovery', 'suspendCapture', err as Object);
      }
    }
    const keepCamera = accepted && media.state.cameraEnabled && camera.isActive() &&
      camera.getPublishedTrackSid().length > 0;
    this.audioSource = keepMic ? media.audioSource : 0;
    this.videoSource = keepCamera ? camera.getVideoSourceHandle() : 0;
    media.state.micEnabled = false;
    media.state.cameraEnabled = false;
    // A pending publish or unmute has no confirmed owner to restore.
    if (!keepMic && media.audioSource > 0) media.retireMic();
    if (!keepCamera && (camera.isActive() || camera.getVideoSourceHandle() > 0)) media.retireCamera();
  }

  public resume(media: RecoveryMedia, lifecycle: SessionLifecycleTransitionSummary): RecoveryApplication {
    const restore: RecoveryApplication = { microphone: false, camera: false };
    if (media.generation !== this.generation || media.room !== this.room || media.driver !== this.driver ||
      !lifecycle.startupCommitted || lifecycle.reconnectPending || !lifecycle.operationalReady) return restore;
    const ownsMic = this.audioSource > 0 && this.audioSource === media.audioSource;
    const camera = media.camera;
    const ownsCamera = this.videoSource > 0 && this.videoSource === camera.getVideoSourceHandle();
    try {
      const result = this.driver.onReconnectCompleted(this.generation);
      const snapshot = this.driver.snapshotV2();
      if (result.status === 0 && result.accepted && snapshot.sessionGeneration === BigInt(this.generation) &&
        lifecycle.allowAutoResumeMediaAfterReconnect && !lifecycle.listenOnly) {
        restore.microphone = ownsMic && (result.actions & MEDIA_ACTION_RESUME_MIC) !== 0 &&
          snapshot.micDesired && snapshot.micEffective;
        restore.camera = ownsCamera && (result.actions & MEDIA_ACTION_RESUME_CAM) !== 0 &&
          snapshot.camDesired && snapshot.camEffective;
      }
    } catch (err) {
      CohavoraLogger.warn('MeetingMediaRecovery', 'resume', err as Object);
    }
    // The microphone path re-resolves its own source before unmuting. A camera
    // without a live SID must be retired before the same intent can republish.
    if (ownsMic && !restore.microphone) media.retireMic();
    if (ownsCamera) {
      let sid = '';
      if (restore.camera) {
        try {
          sid = KernelNativeBridge.roomResolveLocalTrackSid(this.room, camera.getPublishedTrackSid(), this.videoSource);
        } catch (err) {
          CohavoraLogger.warn('MeetingMediaRecovery', 'resolveCamera', err as Object);
        }
      }
      if (sid.length > 0) camera.updatePublishedTrackSid(sid);
      else media.retireCamera();
    }
    return restore;
  }
}
