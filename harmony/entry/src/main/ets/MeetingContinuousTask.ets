// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common, wantAgent, WantAgent } from '@kit.AbilityKit';
import { avSession } from '@kit.AVSessionKit';
import { backgroundTaskManager } from '@kit.BackgroundTasksKit';
import { Callback, deviceInfo } from '@kit.BasicServicesKit';

/**
 * Coordinates HarmonyOS continuous background running task and @kit.AVSessionKit media/call
 * session metadata & system lock-screen controls for active meetings and 1v1 calls.
 */
export class MeetingContinuousTask {
  private readonly context: common.UIAbilityContext;
  private active: boolean = false;
  private currentMicMuted: boolean = false;
  private currentVideoCall: boolean = false;
  private session: avSession.AVSession | null = null;
  private sessionType: 'voice_call' | 'video_call' = 'voice_call';
  private launchAgent: WantAgent | null = null;
  private screenShareTaskId: number = -1;
  private shareRequested: boolean = false;
  private shareTransition: Promise<void> = Promise.resolve();
  private listenersBound: boolean = false;

  public onToggleMute: () => void = () => {};
  public onHangup: () => void = () => {};
  public onAnswer: () => void = () => {};
  public onSystemTaskCanceled: (reason: number) => void = (_reason: number) => {};
  public onSystemTaskSuspended: (suspended: boolean, reason: number) => void =
    (_suspended: boolean, _reason: number) => {};

  private readonly cancelHandler: Callback<backgroundTaskManager.ContinuousTaskCancelInfo> =
    (info: backgroundTaskManager.ContinuousTaskCancelInfo) => {
      if (this.screenShareTaskId > 0 && info.id === this.screenShareTaskId) {
        this.screenShareTaskId = -1;
      } else {
        this.active = false;
      }
      this.onSystemTaskCanceled(info.reason);
    };

  private readonly suspendHandler: Callback<backgroundTaskManager.ContinuousTaskSuspendInfo> =
    (info: backgroundTaskManager.ContinuousTaskSuspendInfo) => {
      if (
        deviceInfo.sdkApiVersion >= 26 &&
        info.suspendReason === backgroundTaskManager.ContinuousTaskSuspendReason.SYSTEM_SUSPEND_AUDIO_PLAYBACK_MUTE
      ) {
        this.onSystemTaskSuspended(info.suspendState, info.suspendReason);
        return;
      }
      this.onSystemTaskSuspended(info.suspendState, info.suspendReason);
    };

  private readonly activeHandler: Callback<backgroundTaskManager.ContinuousTaskActiveInfo> =
    (_info: backgroundTaskManager.ContinuousTaskActiveInfo) => {
      this.onSystemTaskSuspended(false, 0);
    };

  constructor(context: common.UIAbilityContext) {
    this.context = context;
  }

  public isActive(): boolean {
    return this.active;
  }

  private async ensureLaunchAgent(): Promise<WantAgent> {
    if (this.launchAgent !== null) {
      return this.launchAgent;
    }
    const info: wantAgent.WantAgentInfo = {
      wants: [
        {
          bundleName: this.context.abilityInfo.bundleName,
          abilityName: this.context.abilityInfo.name
        }
      ],
      actionType: wantAgent.OperationType.START_ABILITY,
      requestCode: 7001,
      actionFlags: [wantAgent.WantAgentFlags.UPDATE_PRESENT_FLAG]
    };
    const agent: WantAgent = await wantAgent.getWantAgent(info);
    this.launchAgent = agent;
    return agent;
  }

  private resolveBgModes(micMuted: boolean): Array<string> {
    return micMuted
      ? ['audioPlayback', 'voip']
      : ['audioPlayback', 'audioRecording', 'voip'];
  }

  private bindLifecycleEvents(): void {
    if (this.listenersBound) {
      return;
    }
    if (deviceInfo.sdkApiVersion >= 15) {
      try {
        backgroundTaskManager.on('continuousTaskCancel', this.cancelHandler);
      } catch (_cErr) {
      }
    }
    if (deviceInfo.sdkApiVersion >= 20) {
      try {
        backgroundTaskManager.on('continuousTaskSuspend', this.suspendHandler);
      } catch (_sErr) {
      }
      try {
        backgroundTaskManager.on('continuousTaskActive', this.activeHandler);
      } catch (_aErr) {
      }
    }
    this.listenersBound = true;
  }

  private unbindLifecycleEvents(): void {
    if (!this.listenersBound) {
      return;
    }
    this.listenersBound = false;
    if (deviceInfo.sdkApiVersion >= 15) {
      try {
        backgroundTaskManager.off('continuousTaskCancel', this.cancelHandler);
      } catch (_cErr) {
      }
    }
    if (deviceInfo.sdkApiVersion >= 20) {
      try {
        backgroundTaskManager.off('continuousTaskSuspend', this.suspendHandler);
      } catch (_sErr) {
      }
      try {
        backgroundTaskManager.off('continuousTaskActive', this.activeHandler);
      } catch (_aErr) {
      }
    }
  }

  public async ensureStarted(
    title: string = 'Cohavora Meeting',
    subtitle: string = 'Active Call',
    isVideoCall: boolean = false,
    micMuted: boolean = false
  ): Promise<void> {
    this.currentMicMuted = micMuted;
    this.currentVideoCall = isVideoCall;
    this.bindLifecycleEvents();
    if (!this.active) {
      try {
        const agent: WantAgent = await this.ensureLaunchAgent();
        const modes: Array<string> = this.resolveBgModes(micMuted);
        try {
          await backgroundTaskManager.startBackgroundRunning(this.context, modes, agent);
        } catch (_multiModeErr) {
          await backgroundTaskManager.startBackgroundRunning(
            this.context,
            ['audioPlayback', 'audioRecording'],
            agent
          );
        }
        this.active = true;
      } catch (_err) {
      }
    }
    await this.ensureAvSessionStarted(title, subtitle, isVideoCall);
  }

  public async setMicrophoneMuted(muted: boolean): Promise<void> {
    const changed: boolean = this.currentMicMuted !== muted;
    this.currentMicMuted = muted;
    if (this.active && changed) {
      try {
        await backgroundTaskManager.updateBackgroundRunning(
          this.context,
          this.resolveBgModes(muted)
        );
      } catch (_uErr) {
        try {
          const fallbackModes: Array<string> = muted ? ['audioPlayback'] : ['audioPlayback', 'audioRecording'];
          await backgroundTaskManager.updateBackgroundRunning(this.context, fallbackModes);
        } catch (_fErr) {
        }
      }
    }
    if (this.session !== null) {
      try {
        await this.session.setAVCallState({
          state: avSession.CallState.CALL_STATE_ACTIVE,
          muted: muted
        });
      } catch (_avErr) {
      }
    }
  }

  public async setScreenShareTaskActive(activeShare: boolean): Promise<void> {
    if (deviceInfo.sdkApiVersion < 22) {
      return;
    }
    this.shareRequested = activeShare;
    this.shareTransition = this.shareTransition.then(() => this.applyScreenShareTask());
    await this.shareTransition;
  }

  private async applyScreenShareTask(): Promise<void> {
    if (this.shareRequested) {
      if (this.screenShareTaskId > 0) {
        return;
      }
      try {
        const agent: WantAgent = await this.ensureLaunchAgent();
        if (!this.shareRequested) return;
        const req: backgroundTaskManager.ContinuousTaskRequest = new backgroundTaskManager.ContinuousTaskRequest();
        req.backgroundTaskModes = [backgroundTaskManager.BackgroundTaskMode.MODE_AV_PLAYBACK_AND_RECORD];
        req.backgroundTaskSubmodes = [
          backgroundTaskManager.BackgroundTaskSubmode.SUBMODE_SCREEN_RECORD_NORMAL_NOTIFICATION
        ];
        req.wantAgent = agent;
        req.combinedTaskNotification = true;
        const notif: backgroundTaskManager.ContinuousTaskNotification =
          await backgroundTaskManager.startBackgroundRunning(this.context, req);
        if (notif.continuousTaskId !== undefined && notif.continuousTaskId > 0) {
          this.screenShareTaskId = notif.continuousTaskId;
        }
      } catch (_err) {
      }
      return;
    }
    if (this.screenShareTaskId > 0) {
      const taskId: number = this.screenShareTaskId;
      this.screenShareTaskId = -1;
      try {
        await backgroundTaskManager.stopBackgroundRunning(this.context, taskId);
      } catch (_stopErr) {
      }
    }
  }

  private async ensureAvSessionStarted(
    title: string,
    subtitle: string,
    isVideoCall: boolean
  ): Promise<void> {
    const desiredType: 'voice_call' | 'video_call' = isVideoCall ? 'video_call' : 'voice_call';
    if (this.session !== null && this.sessionType !== desiredType) {
      await this.destroyAvSessionOnly();
    }
    if (this.session === null) {
      try {
        const avs: avSession.AVSession = await avSession.createAVSession(
          this.context,
          'cohavora_meeting',
          desiredType
        );
        this.sessionType = desiredType;
        avs.on('toggleCallMute', () => {
          this.onToggleMute();
        });
        avs.on('hangUp', () => {
          this.onHangup();
        });
        avs.on('answer', () => {
          this.onAnswer();
        });
        try {
          const agent: WantAgent = await this.ensureLaunchAgent();
          await avs.setLaunchAbility(agent);
        } catch (_laErr) {
        }
        await avs.activate();
        this.session = avs;
      } catch (_avErr) {
        this.session = null;
      }
    }
    await this.updateMetadata(title, subtitle, !this.currentMicMuted, isVideoCall);
  }

  public async updateMetadata(
    title: string,
    subtitle: string,
    micEnabled: boolean,
    isVideoCall: boolean = this.currentVideoCall
  ): Promise<void> {
    this.currentMicMuted = !micEnabled;
    this.currentVideoCall = isVideoCall;
    const desiredType: 'voice_call' | 'video_call' = isVideoCall ? 'video_call' : 'voice_call';
    if (this.session !== null && this.sessionType !== desiredType) {
      await this.ensureAvSessionStarted(title, subtitle, isVideoCall);
      return;
    }
    if (this.session === null) {
      return;
    }
    try {
      await this.session.setCallMetadata({
        name: title.length > 0 ? title : 'Cohavora',
        phoneNumber: subtitle
      });
      await this.session.setAVCallState({
        state: avSession.CallState.CALL_STATE_ACTIVE,
        muted: !micEnabled
      });
    } catch (_err) {
    }
  }

  private async destroyAvSessionOnly(): Promise<void> {
    const avs: avSession.AVSession | null = this.session;
    this.session = null;
    if (avs !== null) {
      try {
        avs.off('toggleCallMute');
        avs.off('hangUp');
        avs.off('answer');
      } catch (_offErr) {
      }
      try {
        await avs.deactivate();
      } catch (_dErr) {
      }
      try {
        await avs.destroy();
      } catch (_desErr) {
      }
    }
  }

  public async stop(): Promise<void> {
    const wasActive: boolean = this.active;
    this.active = false;
    this.unbindLifecycleEvents();
    await this.setScreenShareTaskActive(false);
    await this.destroyAvSessionOnly();
    if (!wasActive) {
      return;
    }
    try {
      await backgroundTaskManager.stopBackgroundRunning(this.context);
    } catch (_err) {
    }
  }
}
