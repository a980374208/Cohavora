// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common, Want, wantAgent, WantAgent } from '@kit.AbilityKit';
import { floatingBall, floatView, window } from '@kit.ArkUI';
import { Callback, deviceInfo } from '@kit.BasicServicesKit';
import { notificationManager } from '@kit.NotificationKit';
import { OverlayWindowAdapter, ParentWindowBounds } from 'feature_annotation';
import { EntryStrings } from './EntryStrings';

export const SHARE_BAR_WINDOW_NAME: string = 'cohavora_share_floating_bar';
export const SHARE_BAR_PAUSED_KEY: string = 'cohavora_share_bar_paused';
export const SHARE_BAR_ELAPSED_KEY: string = 'cohavora_share_bar_elapsed';
export const SHARE_BAR_CONTENT_VISIBLE_KEY: string = 'cohavora_share_bar_content_visible';
export const SHARE_BAR_MODE_KEY: string = 'cohavora_share_bar_mode';
export const WANT_EXTRA_SHARE_ACTION: string = 'cohavora_share_action';
export const SCREEN_SHARE_NOTIFICATION_ID: number = 9105;

/**
 * Adaptive floating screen-share control bar & background notification controller:
 * 1. API 26+: FloatView HORIZONTAL_BAR bound with FloatingBall (live toggle between bar & ball).
 * 2. API 20+: FloatingBall with live elapsed time updates + tap-to-restoreMainWindow.
 * 3. Foreground fallback: SubWindow via createSubWindowWithOptions / TYPE_FLOAT via OverlayWindowAdapter.
 * 4. Background fallback when floatingBall is unsupported/denied: persistent SOCIAL/SERVICE notification.
 */
export class ScreenShareFloatingController {
  private readonly context: common.UIAbilityContext;
  private barWindow: window.Window | null = null;
  private floatBallCtrl: floatingBall.FloatingBallController | null = null;
  private floatViewCtrl: floatView.FloatViewController | null = null;
  private floatingBallActive: boolean = false;
  private floatViewBound: boolean = false;
  private floatViewActive: boolean = false;
  private visible: boolean = false;
  private visibilityTransition: Promise<void> | null = null;
  private requestedVisibility: boolean = false;
  private requestedStage: window.WindowStage | null = null;
  private notificationTransition: Promise<void> = Promise.resolve();
  private notificationRevision: number = 0;
  private backgroundShareActive: boolean = false;
  private backgroundShareAudio: boolean = false;
  private slotCreated: boolean = false;
  private notificationActive: boolean = false;
  private lastNotifySec: number = -1;
  private lastNotifyAudio: boolean = false;
  private lastBallSec: number = -1;
  private lastBallPaused: boolean = false;
  private currentPaused: boolean = false;
  private currentElapsedSec: number = 0;

  private readonly floatBallClickHandler: Callback<void> = () => {
    this.restoreMainWindowFromBall();
  };

  private readonly floatBallStateHandler: Callback<floatingBall.FloatingBallState> =
    (state: floatingBall.FloatingBallState) => {
      this.floatingBallActive = state === floatingBall.FloatingBallState.STARTED;
    };

  constructor(context: common.UIAbilityContext) {
    this.context = context;
    AppStorage.setOrCreate(SHARE_BAR_PAUSED_KEY, false);
    AppStorage.setOrCreate(SHARE_BAR_ELAPSED_KEY, '00:00');
    AppStorage.setOrCreate(SHARE_BAR_CONTENT_VISIBLE_KEY, true);
    AppStorage.setOrCreate(SHARE_BAR_MODE_KEY, 'SubWindow');
  }

  public getSubWindowIds(): Array<number> {
    if (this.barWindow === null) {
      return [];
    }
    try {
      const props: window.WindowProperties = this.barWindow.getWindowProperties();
      if (props.id > 0) {
        return [props.id];
      }
    } catch (_err) {
    }
    return [];
  }

  public isOpen(): boolean {
    return this.barWindow !== null || this.floatingBallActive || this.floatViewActive;
  }

  public isFloatingBallRunning(): boolean {
    return this.floatingBallActive;
  }

  private formatElapsed(elapsedSec: number): string {
    const total: number = Math.max(0, Math.floor(elapsedSec));
    const mins: number = Math.floor(total / 60);
    const secs: number = total % 60;
    const mm: string = mins < 10 ? `0${mins}` : `${mins}`;
    const ss: string = secs < 10 ? `0${secs}` : `${secs}`;
    return `${mm}:${ss}`;
  }

  private buildFloatingBallParams(paused: boolean, elapsedSec: number): floatingBall.FloatingBallParams {
    const elapsedText: string = this.formatElapsed(elapsedSec);
    return {
      template: floatingBall.FloatingBallTemplate.NORMAL,
      title: EntryStrings.shareNotificationTitle(),
      content: paused ? `${elapsedText} (II)` : elapsedText,
      backgroundColor: '#111824'
    };
  }

  private restoreMainWindowFromBall(): void {
    const fb: floatingBall.FloatingBallController | null = this.floatBallCtrl;
    if (fb === null) {
      return;
    }
    const want: Want = {
      bundleName: this.context.abilityInfo.bundleName,
      abilityName: this.context.abilityInfo.name
    };
    fb.restoreMainWindow(want).catch(() => {});
  }

  public updateState(paused: boolean, elapsedSec: number, capturedContentVisible: boolean = true): void {
    this.currentPaused = paused;
    this.currentElapsedSec = Math.max(0, Math.floor(elapsedSec));
    AppStorage.setOrCreate(SHARE_BAR_PAUSED_KEY, paused);
    AppStorage.setOrCreate(SHARE_BAR_ELAPSED_KEY, this.formatElapsed(this.currentElapsedSec));
    AppStorage.setOrCreate(SHARE_BAR_CONTENT_VISIBLE_KEY, capturedContentVisible);
    if (
      this.floatBallCtrl !== null &&
      this.floatingBallActive &&
      (this.lastBallSec !== this.currentElapsedSec || this.lastBallPaused !== paused)
    ) {
      this.lastBallSec = this.currentElapsedSec;
      this.lastBallPaused = paused;
      this.floatBallCtrl.updateFloatingBall(
        this.buildFloatingBallParams(paused, this.currentElapsedSec)
      ).catch(() => {});
    }
  }

  private async ensureServiceSlot(): Promise<void> {
    if (this.slotCreated) {
      return;
    }
    try {
      await notificationManager.addSlot(notificationManager.SlotType.SERVICE_INFORMATION);
      this.slotCreated = true;
    } catch (_err) {
    }
  }

  private async buildShareWantAgent(requestCode: number, action: string): Promise<WantAgent> {
    const params: Record<string, Object> = {};
    params[WANT_EXTRA_SHARE_ACTION] = action;
    const info: wantAgent.WantAgentInfo = {
      wants: [
        {
          bundleName: this.context.abilityInfo.bundleName,
          abilityName: this.context.abilityInfo.name,
          parameters: params
        }
      ],
      actionType: wantAgent.OperationType.START_ABILITY,
      requestCode: requestCode,
      actionFlags: [wantAgent.WantAgentFlags.UPDATE_PRESENT_FLAG]
    };
    return wantAgent.getWantAgent(info);
  }

  public async syncBackgroundNotification(
    isLocalSharing: boolean,
    appInForeground: boolean,
    systemAudioOn: boolean
  ): Promise<void> {
    this.backgroundShareActive = isLocalSharing && !appInForeground;
    this.backgroundShareAudio = systemAudioOn;
    await this.reconcileNotification();
  }

  private async reconcileNotification(): Promise<void> {
    const revision = ++this.notificationRevision;
    this.notificationTransition = this.notificationTransition.then(async (): Promise<void> => {
      if (revision === this.notificationRevision) {
        await this.applyNotification(this.backgroundShareActive && !this.floatingBallActive, this.backgroundShareAudio);
      }
    });
    await this.notificationTransition;
  }

  private async applyNotification(shouldShow: boolean, systemAudioOn: boolean): Promise<void> {
    if (!shouldShow) {
      await this.cancelNotificationNow();
      return;
    }
    if (
      this.notificationActive &&
      Math.abs(this.currentElapsedSec - this.lastNotifySec) < 5 &&
      systemAudioOn === this.lastNotifyAudio
    ) {
      return;
    }
    await this.ensureServiceSlot();
    try {
      const returnAgent: WantAgent = await this.buildShareWantAgent(9104, 'return');
      const audioAgent: WantAgent = await this.buildShareWantAgent(9106, 'toggle_audio');
      const stopAgent: WantAgent = await this.buildShareWantAgent(9107, 'stop');
      const elapsedText: string = this.formatElapsed(this.currentElapsedSec);

      const req: notificationManager.NotificationRequest = {
        id: SCREEN_SHARE_NOTIFICATION_ID,
        notificationSlotType: notificationManager.SlotType.SERVICE_INFORMATION,
        content: {
          notificationContentType: notificationManager.ContentType.NOTIFICATION_CONTENT_BASIC_TEXT,
          normal: {
            title: EntryStrings.shareNotificationTitle(),
            text: EntryStrings.shareNotificationBody(elapsedText, systemAudioOn),
            additionalText: EntryStrings.appName()
          }
        },
        wantAgent: returnAgent,
        actionButtons: [
          {
            title: EntryStrings.shareAudioBtn(systemAudioOn),
            wantAgent: audioAgent
          },
          {
            title: EntryStrings.shareStopBtn(),
            wantAgent: stopAgent
          }
        ],
        isOngoing: true,
        isAlertOnce: true,
        tapDismissed: false
      };
      await notificationManager.publish(req);
      this.notificationActive = true;
      this.lastNotifySec = this.currentElapsedSec;
      this.lastNotifyAudio = systemAudioOn;
    } catch (_err) {
    }
  }

  public async cancelNotification(): Promise<void> {
    await this.syncBackgroundNotification(false, true, false);
  }

  private async cancelNotificationNow(): Promise<void> {
    if (!this.notificationActive) {
      return;
    }
    this.notificationActive = false;
    this.lastNotifySec = -1;
    try {
      await notificationManager.cancel(SCREEN_SHARE_NOTIFICATION_ID);
    } catch (_err) {
    }
  }

  private async startFloatingBallOrFloatView(density: number): Promise<boolean> {
    if (deviceInfo.sdkApiVersion < 20) {
      return false;
    }
    let fbSupported: boolean = false;
    try {
      fbSupported = floatingBall.isFloatingBallEnabled();
    } catch (_err) {
      fbSupported = false;
    }
    if (!fbSupported) {
      return false;
    }

    let fbCtrl: floatingBall.FloatingBallController | null = null;
    try {
      fbCtrl = await floatingBall.create({ context: this.context });
      fbCtrl.on('click', this.floatBallClickHandler);
      fbCtrl.on('stateChange', this.floatBallStateHandler);
      this.floatBallCtrl = fbCtrl;

      const ballParams: floatingBall.FloatingBallParams = this.buildFloatingBallParams(
        this.currentPaused,
        this.currentElapsedSec
      );

      if (deviceInfo.sdkApiVersion >= 26) {
        let fvSupported: boolean = false;
        try {
          fvSupported = floatView.isFloatViewEnabled();
        } catch (_fvErr) {
          fvSupported = false;
        }
        if (fvSupported) {
          try {
            const fvCtrl: floatView.FloatViewController = await floatView.create({
              context: this.context,
              templateType: floatView.FloatViewTemplateType.HORIZONTAL_BAR
            });
            this.floatViewCtrl = fvCtrl;
            await fvCtrl.setUIContext('pages/ScreenShareFloatingBarPage');
            try {
              const limits: floatView.FloatViewLimits = floatView.getFloatViewLimits(
                floatView.FloatViewTemplateType.HORIZONTAL_BAR
              );
              const rawW: number = Math.round(310 * density);
              const rawH: number = Math.round(48 * density);
              const clampedW: number = Math.max(limits.minSize.width, Math.min(limits.maxSize.width, rawW));
              const clampedH: number = Math.max(limits.minSize.height, Math.min(limits.maxSize.height, rawH));
              await fvCtrl.setWindowSize({ width: clampedW, height: clampedH });
            } catch (_szErr) {
            }
            await floatView.bind(fvCtrl, fbCtrl, ballParams);
            this.floatViewBound = true;
            await fvCtrl.start();
            this.floatViewActive = true;
            this.floatingBallActive = true;
            AppStorage.setOrCreate(SHARE_BAR_MODE_KEY, 'FloatView');
            return true;
          } catch (_fvBindErr) {
            await this.teardownFloatViewOnly();
          }
        }
      }

      if (deviceInfo.sdkApiVersion >= 24) {
        try {
          await fbCtrl.setFloatingBallVisibilityInApp(false);
        } catch (_visErr) {
        }
      }
      await fbCtrl.startFloatingBall(ballParams);
      this.floatingBallActive = true;
      AppStorage.setOrCreate(SHARE_BAR_MODE_KEY, 'FloatingBall');
      return true;
    } catch (_fbErr) {
      await this.teardownFloatingBallAndView();
      return false;
    }
  }

  private async teardownFloatViewOnly(): Promise<void> {
    const fv: floatView.FloatViewController | null = this.floatViewCtrl;
    const fb: floatingBall.FloatingBallController | null = this.floatBallCtrl;
    this.floatViewActive = false;
    if (fv !== null) {
      try {
        await fv.stop();
      } catch (_sErr) {
      }
      if (this.floatViewBound && fb !== null) {
        try {
          await floatView.unbind(fv, fb);
        } catch (_uErr) {
        }
      }
    }
    this.floatViewBound = false;
    this.floatViewCtrl = null;
  }

  private async teardownFloatingBallAndView(): Promise<void> {
    await this.teardownFloatViewOnly();
    const fb: floatingBall.FloatingBallController | null = this.floatBallCtrl;
    this.floatBallCtrl = null;
    this.floatingBallActive = false;
    this.lastBallSec = -1;
    if (fb !== null) {
      try {
        await fb.stopFloatingBall();
      } catch (_stopErr) {
      }
      try {
        fb.off('click', this.floatBallClickHandler);
        fb.off('stateChange', this.floatBallStateHandler);
      } catch (_offErr) {
      }
    }
  }

  public syncVisibility(
    shouldShow: boolean,
    windowStage: window.WindowStage | null
  ): Promise<void> {
    if (shouldShow && this.requestedVisibility && this.requestedStage !== windowStage) {
      // Retire resources owned by the previous stage before reusing the window name.
      this.requestVisibility(false, null);
    }
    if (this.visibilityTransition === null && shouldShow === this.visible && shouldShow === this.isOpen()) {
      return Promise.resolve();
    }
    return this.requestVisibility(shouldShow, windowStage);
  }

  private requestVisibility(shouldShow: boolean, windowStage: window.WindowStage | null): Promise<void> {
    const previous = this.visibilityTransition;
    if (previous !== null && this.requestedVisibility === shouldShow) return previous;
    this.requestedVisibility = shouldShow;
    this.requestedStage = shouldShow ? windowStage : null;
    const change = (previous?.catch(() => {}) ?? Promise.resolve()).then(async (): Promise<void> => {
      if (shouldShow) {
        if (!this.requestedVisibility || this.requestedStage !== windowStage) return;
        if (this.isOpen()) return;
        const bounds: ParentWindowBounds = await OverlayWindowAdapter.resolveParentBounds(windowStage);
        if (!this.requestedVisibility || this.requestedStage !== windowStage) return;
        const startedNativeFloat: boolean = await this.startFloatingBallOrFloatView(bounds.density);
        if (!this.requestedVisibility || this.requestedStage !== windowStage) return;
        if (this.floatViewActive) {
          this.visible = true;
          await this.reconcileNotification();
          return;
        }
        if (windowStage !== null) {
          const wPx: number = Math.min(bounds.widthPx - Math.round(24 * bounds.density), Math.round(310 * bounds.density));
          const hPx: number = Math.round(48 * bounds.density);
          const xPx: number = bounds.leftPx + Math.max(0, Math.round((bounds.widthPx - wPx) / 2));
          const yPx: number = bounds.topPx + Math.round(48 * bounds.density);
          if (!startedNativeFloat) {
            AppStorage.setOrCreate(
              SHARE_BAR_MODE_KEY,
              OverlayWindowAdapter.hasSystemFloatPermission() ? 'TYPE_FLOAT' : 'SubWindow'
            );
          }
          const win: window.Window | null = await OverlayWindowAdapter.openAdaptiveWindow(
            windowStage,
            this.context,
            SHARE_BAR_WINDOW_NAME,
            'pages/ScreenShareFloatingBarPage',
            wPx,
            hPx,
            xPx,
            yPx,
            true
          );
          if (win !== null) {
            this.barWindow = win;
            this.visible = true;
          }
        } else if (startedNativeFloat) {
          this.visible = true;
        }
        if (this.floatingBallActive) {
          await this.reconcileNotification();
        }
      } else {
        await this.hideNow();
      }
    });
    this.visibilityTransition = change;
    const clear = (): void => {
      if (this.visibilityTransition === change) this.visibilityTransition = null;
    };
    change.then(clear, clear);
    return change;
  }

  public async hide(): Promise<void> {
    const cancel = this.cancelNotification();
    await this.requestVisibility(false, null);
    await cancel;
  }

  private async hideNow(): Promise<void> {
    this.visible = false;
    AppStorage.setOrCreate(SHARE_BAR_CONTENT_VISIBLE_KEY, true);
    await this.teardownFloatingBallAndView();
    await this.reconcileNotification();
    const win: window.Window | null = this.barWindow;
    this.barWindow = null;
    if (win !== null) {
      try {
        await win.destroyWindow();
      } catch (_err) {
      }
    }
  }
}
