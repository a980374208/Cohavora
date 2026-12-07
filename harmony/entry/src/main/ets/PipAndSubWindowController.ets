// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { PiPWindow, window } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';
import { AnnotationSubWindowController } from 'feature_annotation';
import { PipPolicy, PipRationalAspect } from 'core_model';

/**
 * Plan A HarmonyOS windowing host:
 * 1. `@kit.ArkUI` `PiPWindow` (VIDEO_MEETING template with mic/hangup controls).
 * 2. `windowStage.createSubWindow` annotation host (`AnnotationSubWindowController`)
 *    with Draw vs Pass-through touch toggle and strict `destroyWindow()` on exit.
 */
export const PIP_SURFACE_COMPONENT_ID: string = 'cohavora_meeting_pip_surface';

export class PipAndSubWindowController {
  private readonly context: common.UIAbilityContext;
  private readonly annotationController: AnnotationSubWindowController = new AnnotationSubWindowController();
  private pipController: PiPWindow.PiPController | null = null;
  private pipComponentController: XComponentController = new XComponentController();
  private pipTemplateType: PiPWindow.PiPTemplateType | null = null;
  private pipAutoStartEnabled: boolean = false;
  private pipActive: boolean = false;
  private pipSettingAllowed: boolean = true;

  public onPipMicToggle: () => void = () => {};
  public onPipCameraSwitch: () => void = () => {};
  public onPipHangup: () => void = () => {};
  public onPipActiveChanged: (active: boolean) => void = (_active: boolean) => {};

  constructor(context: common.UIAbilityContext) {
    this.context = context;
  }

  private updatePipActive(active: boolean): void {
    if (this.pipActive === active) {
      return;
    }
    this.pipActive = active;
    this.onPipActiveChanged(active);
  }

  public isPipActive(): boolean {
    return this.pipActive;
  }

  public getAnnotationController(): AnnotationSubWindowController {
    return this.annotationController;
  }

  public getPipComponentController(): XComponentController {
    return this.pipComponentController;
  }

  public async ensurePipConfigured(
    inMeeting: boolean,
    connected: boolean,
    isSharingLocalScreen: boolean,
    hasRemoteShare: boolean,
    micMuted: boolean,
    isDirectCall: boolean = false,
    cameraOn: boolean = true
  ): Promise<void> {
    let pipSupported: boolean = false;
    try {
      pipSupported = PiPWindow.isPiPEnabled();
    } catch (_err) {
      pipSupported = false;
    }
    if (!pipSupported) {
      this.updatePipActive(false);
      return;
    }
    const targetTemplate: PiPWindow.PiPTemplateType = isDirectCall
      ? PiPWindow.PiPTemplateType.VIDEO_CALL
      : PiPWindow.PiPTemplateType.VIDEO_MEETING;
    if (this.pipController !== null && this.pipTemplateType !== targetTemplate) {
      await this.stopPip();
    }

    const shouldAuto: boolean = PipPolicy.shouldEnterPipOnBackground(
      inMeeting,
      connected,
      isSharingLocalScreen
    );
    const aspect: PipRationalAspect = PipPolicy.resolveAspectRatio(hasRemoteShare, !hasRemoteShare);
    const contentW: number = aspect.numerator * 120;
    const contentH: number = aspect.denominator * 120;

    if (this.pipController === null && inMeeting && connected) {
      try {
        const controlGroups: Array<PiPWindow.PiPControlGroup> = isDirectCall
          ? [
            PiPWindow.VideoCallControlGroup.MICROPHONE_SWITCH,
            PiPWindow.VideoCallControlGroup.CAMERA_SWITCH,
            PiPWindow.VideoCallControlGroup.HANG_UP_BUTTON
          ]
          : [
            PiPWindow.VideoMeetingControlGroup.MICROPHONE_SWITCH,
            PiPWindow.VideoMeetingControlGroup.CAMERA_SWITCH,
            PiPWindow.VideoMeetingControlGroup.HANG_UP_BUTTON
          ];
        const config: PiPWindow.PiPConfiguration = {
          context: this.context,
          componentController: this.pipComponentController,
          templateType: targetTemplate,
          contentWidth: contentW,
          contentHeight: contentH,
          controlGroups: controlGroups
        };
        if (deviceInfo.sdkApiVersion >= 22) {
          config.cornerAdsorptionEnabled = true;
        }
        const ctrl: PiPWindow.PiPController = await PiPWindow.create(config);
        this.pipController = ctrl;
        this.pipTemplateType = targetTemplate;
        if (deviceInfo.sdkApiVersion >= 20) {
          try {
            this.pipSettingAllowed = await ctrl.getPiPSettingSwitch();
          } catch (_swErr) {
            this.pipSettingAllowed = true;
          }
        } else {
          this.pipSettingAllowed = true;
        }
        ctrl.on('controlEvent', (control: PiPWindow.ControlEventParam) => {
          if (control.controlType === PiPWindow.PiPControlType.MICROPHONE_SWITCH) {
            this.onPipMicToggle();
          } else if (control.controlType === PiPWindow.PiPControlType.CAMERA_SWITCH) {
            this.onPipCameraSwitch();
          } else if (control.controlType === PiPWindow.PiPControlType.HANG_UP_BUTTON) {
            this.onPipHangup();
          }
        });
        ctrl.on('stateChange', (state: PiPWindow.PiPState, _reason: string) => {
          if (state === PiPWindow.PiPState.ABOUT_TO_START || state === PiPWindow.PiPState.STARTED) {
            this.updatePipActive(true);
          } else if (
            state === PiPWindow.PiPState.ABOUT_TO_STOP ||
            state === PiPWindow.PiPState.STOPPED ||
            state === PiPWindow.PiPState.ABOUT_TO_RESTORE ||
            state === PiPWindow.PiPState.ERROR
          ) {
            this.updatePipActive(false);
          }
        });
        if (deviceInfo.sdkApiVersion >= 22) {
          try {
            ctrl.on('activeStatusChange', (active: boolean) => {
              this.updatePipActive(active);
            });
          } catch (_actErr) {
          }
        }
      } catch (_err) {
        this.pipController = null;
        this.pipTemplateType = null;
        this.updatePipActive(false);
      }
    }

    if (this.pipController !== null) {
      try {
        const effectiveAuto: boolean = shouldAuto && this.pipSettingAllowed;
        if (this.pipAutoStartEnabled !== effectiveAuto) {
          this.pipController.setAutoStartEnabled(effectiveAuto);
          this.pipAutoStartEnabled = effectiveAuto;
        }
        this.pipController.updateContentSize(contentW, contentH);
        this.pipController.updatePiPControlStatus(
          PiPWindow.PiPControlType.MICROPHONE_SWITCH,
          micMuted ? PiPWindow.PiPControlStatus.CLOSE : PiPWindow.PiPControlStatus.OPEN
        );
        this.pipController.updatePiPControlStatus(
          PiPWindow.PiPControlType.CAMERA_SWITCH,
          cameraOn ? PiPWindow.PiPControlStatus.OPEN : PiPWindow.PiPControlStatus.CLOSE
        );
      } catch (_err) {
      }
    }
  }

  public async startManualPip(): Promise<boolean> {
    if (this.pipController === null) {
      return false;
    }
    try {
      await this.pipController.startPiP();
      return true;
    } catch (_err) {
      return false;
    }
  }

  public async stopPip(): Promise<void> {
    if (this.pipController === null) {
      this.updatePipActive(false);
      return;
    }
    try {
      this.pipController.setAutoStartEnabled(false);
      this.pipAutoStartEnabled = false;
      await this.pipController.stopPiP();
    } catch (_err) {
    }
    try {
      this.pipController.off('controlEvent');
      this.pipController.off('stateChange');
      if (deviceInfo.sdkApiVersion >= 22) {
        this.pipController.off('activeStatusChange');
      }
    } catch (_err) {
    }
    this.pipController = null;
    this.pipTemplateType = null;
    this.updatePipActive(false);
  }

  public async openSubWindowAnnotation(windowStage: window.WindowStage | null): Promise<boolean> {
    if (windowStage === null) {
      return false;
    }
    return this.annotationController.open(
      windowStage,
      'pages/AnnotationSubWindowPage',
      'pages/AnnotationToolbarWindowPage',
      this.context
    );
  }

  public async closeSubWindowAnnotation(): Promise<void> {
    await this.annotationController.close();
  }

  public async cleanupAll(): Promise<void> {
    await this.closeSubWindowAnnotation();
    await this.stopPip();
  }
}
