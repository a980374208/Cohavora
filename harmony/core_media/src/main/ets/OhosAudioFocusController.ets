// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { audio } from '@kit.AudioKit';
import { deviceInfo } from '@kit.BasicServicesKit';
import { CohavoraLogger } from 'core_kernel';

const LOG_TAG: string = 'OhosAudioFocus';

export interface AudioFocusCallbacks {
  onPlayoutPaused?: (paused: boolean) => void;
  onCaptureInterrupted?: (interrupted: boolean) => void;
  onFocusPaused?: (paused: boolean) => void;
  onDuckChanged: (ducked: boolean) => void;
}

/**
 * Coordinates HarmonyOS @kit.AudioKit AudioSessionManager & AudioCapturer interrupt events
 * so PSTN phone calls or higher-priority audio streams pause/duck meeting audio cleanly
 * without conflating capture-only interrupts with remote playout muting.
 */
export class OhosAudioFocusController {
  private sessionManager: audio.AudioSessionManager | null = null;
  private boundCapturer: audio.AudioCapturer | null = null;
  private callbacks: AudioFocusCallbacks | null = null;
  private sessionActive: boolean = false;
  private sessionListenersBound: boolean = false;
  private activatingPromise: Promise<void> | null = null;

  private emitPlayoutPaused(paused: boolean): void {
    const cb: AudioFocusCallbacks | null = this.callbacks;
    if (cb === null) {
      return;
    }
    if (cb.onPlayoutPaused !== undefined) {
      cb.onPlayoutPaused(paused);
    } else if (cb.onFocusPaused !== undefined) {
      cb.onFocusPaused(paused);
    }
  }

  private emitCaptureInterrupted(interrupted: boolean): void {
    const cb: AudioFocusCallbacks | null = this.callbacks;
    if (cb !== null && cb.onCaptureInterrupted !== undefined) {
      cb.onCaptureInterrupted(interrupted);
    }
  }

  private readonly onDeactivated = (_ev: audio.AudioSessionDeactivatedEvent): void => {
    this.sessionActive = false;
    this.emitPlayoutPaused(true);
  };

  private readonly onSessionStateChanged = (ev: audio.AudioSessionStateChangedEvent): void => {
    if (ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_PAUSE) {
      this.emitPlayoutPaused(true);
    } else if (
      ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_STOP ||
      ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_TIME_OUT_STOP
    ) {
      this.sessionActive = false;
      this.emitPlayoutPaused(true);
    } else if (ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_RESUME) {
      this.emitPlayoutPaused(false);
    } else if (ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_DUCK) {
      if (this.callbacks !== null) {
        this.callbacks.onDuckChanged(true);
      }
    } else if (ev.stateChangeHint === audio.AudioSessionStateChangeHint.AUDIO_SESSION_STATE_CHANGE_HINT_UNDUCK) {
      if (this.callbacks !== null) {
        this.callbacks.onDuckChanged(false);
      }
    }
  };

  private readonly onInterrupt = (ev: audio.InterruptEvent): void => {
    if (this.callbacks === null) {
      return;
    }
    if (
      ev.hintType === audio.InterruptHint.INTERRUPT_HINT_PAUSE ||
      ev.hintType === audio.InterruptHint.INTERRUPT_HINT_STOP
    ) {
      this.emitCaptureInterrupted(true);
    } else if (ev.hintType === audio.InterruptHint.INTERRUPT_HINT_RESUME) {
      this.emitCaptureInterrupted(false);
    } else if (ev.hintType === audio.InterruptHint.INTERRUPT_HINT_DUCK) {
      this.callbacks.onDuckChanged(true);
    } else if (ev.hintType === audio.InterruptHint.INTERRUPT_HINT_UNDUCK) {
      this.callbacks.onDuckChanged(false);
    }
  };

  public async start(callbacks: AudioFocusCallbacks): Promise<void> {
    this.callbacks = callbacks;
    if (this.sessionActive) {
      return;
    }
    if (this.activatingPromise !== null) {
      await this.activatingPromise;
      return;
    }
    const runPromise: Promise<void> = this.activateSessionInternal();
    this.activatingPromise = runPromise;
    try {
      await runPromise;
    } finally {
      if (this.activatingPromise === runPromise) {
        this.activatingPromise = null;
      }
    }
  }

  private async activateSessionInternal(): Promise<void> {
    try {
      const mgr: audio.AudioManager = audio.getAudioManager();
      if (deviceInfo.sdkApiVersion >= 26) {
        try {
          mgr.getRoutingManager().declareDeviceTypesCompatibility([
            audio.DeviceType.NEARLINK,
            audio.DeviceType.HEARING_AID
          ]);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'declareDeviceTypesCompatibility', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      const sm: audio.AudioSessionManager = mgr.getSessionManager();
      this.sessionManager = sm;
      if (!this.sessionListenersBound) {
        this.sessionListenersBound = true;
        sm.on('audioSessionDeactivated', this.onDeactivated);
        sm.on('audioSessionStateChanged', this.onSessionStateChanged);
      }
      try {
        sm.setAudioSessionScene(audio.AudioSessionScene.AUDIO_SESSION_SCENE_VOICE_COMMUNICATION);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setAudioSessionScene', CohavoraLogger.formatSafeError(err as Object));
      }
      if (deviceInfo.sdkApiVersion >= 21) {
        try {
          await sm.setBluetoothAndNearlinkPreferredRecordCategory(
            audio.BluetoothAndNearlinkPreferredRecordCategory.PREFERRED_LOW_LATENCY
          );
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setPreferredRecordCategory', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      await sm.activateAudioSession({
        concurrencyMode: audio.AudioConcurrencyMode.CONCURRENCY_PAUSE_OTHERS
      });
      if (this.sessionManager === sm) {
        this.sessionActive = true;
      } else {
        try {
          await sm.deactivateAudioSession();
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'deactivateStaleSession', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'activateSessionInternal', err as Object);
      this.sessionActive = false;
    }
  }

  public notifyMuteHint(muted: boolean): void {
    if (deviceInfo.sdkApiVersion >= 24 && this.sessionManager !== null && this.sessionActive) {
      try {
        this.sessionManager.setCapturerMuteHint(muted).catch((err: Object): void => {
          CohavoraLogger.debug(LOG_TAG, 'notifyMuteHint.async', CohavoraLogger.formatSafeError(err));
        });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'notifyMuteHint', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public bindCapturer(capturer: audio.AudioCapturer): void {
    if (this.boundCapturer === capturer) {
      return;
    }
    this.unbindCapturer(this.boundCapturer);
    this.boundCapturer = capturer;
    try {
      capturer.on('audioInterrupt', this.onInterrupt);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'bindCapturer.onInterrupt', err as Object);
    }
  }

  public unbindCapturer(capturer: audio.AudioCapturer | null): void {
    const target: audio.AudioCapturer | null = capturer !== null ? capturer : this.boundCapturer;
    if (target !== null) {
      try {
        target.off('audioInterrupt');
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'unbindCapturer.offInterrupt', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (target === this.boundCapturer || capturer === null) {
      this.boundCapturer = null;
    }
  }

  public stop(): void {
    this.unbindCapturer(null);
    this.callbacks = null;
    const sm: audio.AudioSessionManager | null = this.sessionManager;
    this.sessionManager = null;
    this.sessionActive = false;
    const wasBound: boolean = this.sessionListenersBound;
    this.sessionListenersBound = false;
    if (sm !== null) {
      if (wasBound) {
        try {
          sm.off('audioSessionDeactivated', this.onDeactivated);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'stop.offDeactivated', CohavoraLogger.formatSafeError(err as Object));
        }
        try {
          sm.off('audioSessionStateChanged', this.onSessionStateChanged);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'stop.offStateChanged', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      try {
        sm.deactivateAudioSession().catch((err: Object): void => {
          CohavoraLogger.debug(LOG_TAG, 'stop.deactivateAsync', CohavoraLogger.formatSafeError(err));
        });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.deactivate', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}
