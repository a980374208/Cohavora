// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AbilityConstant, bundleManager, Configuration, ConfigurationConstant, UIAbility, Want } from '@kit.AbilityKit';
import { display, window } from '@kit.ArkUI';
import { Callback, deviceInfo } from '@kit.BasicServicesKit';
import { JSON } from '@kit.ArkTS';
import { i18n } from '@kit.LocalizationKit';
import { CohavoraTheme } from 'core_designsystem';
import { CallType } from 'core_model';
import { WANT_EXTRA_CALL_ACTION, WANT_EXTRA_CALL_ID } from '../CallNotificationController';
import {
  EntryAbilityWantCommand,
  EntryRuntimeBridge
} from '../EntryRuntimeBridge';
import { PushRegistrationStore, PushWakeSignal } from '../PushRegistrationStore';
import { WANT_EXTRA_SHARE_ACTION } from '../ScreenShareFloatingController';

export default class EntryAbility extends UIAbility {
  private mainWindow: window.Window | null = null;
  private windowStageRef: window.WindowStage | null = null;
  private windowStageEventListenerBound: boolean = false;
  private windowStatusListenerBound: boolean = false;
  private foldStatusListenerBound: boolean = false;

  private readonly windowStageEventHandler: Callback<window.WindowStageEventType> =
    (event: window.WindowStageEventType): void => {
      if (
        event === window.WindowStageEventType.SHOWN ||
        event === window.WindowStageEventType.RESUMED
      ) {
        EntryRuntimeBridge.dispatchMainWindowVisible();
      }
    };

  private readonly avoidAreaHandler: () => void = (): void => {
    if (this.mainWindow !== null) {
      this.updateAvoidAreas(this.mainWindow);
    }
  };

  private readonly windowSizeHandler: Callback<window.Size> = (sz: window.Size): void => {
    this.updateWindowWidthPx(sz.width);
  };

  private readonly windowStatusHandler: Callback<window.WindowStatusType> = (status: window.WindowStatusType): void => {
    if (this.mainWindow !== null) {
      this.handleWindowStatusChange(this.mainWindow, status);
    }
  };

  private readonly foldStatusHandler: Callback<display.FoldStatus> = (_status: display.FoldStatus): void => {
    if (this.mainWindow !== null) {
      this.updateAvoidAreas(this.mainWindow);
    }
  };

  private createEmptyWantCommand(): EntryAbilityWantCommand {
    return {
      isSelfCaller: false,
      callAction: '',
      callId: '',
      meetingId: '',
      automationPort: 0,
      automationSecret: '',
      automationReadyFile: '',
      autoLoginAccount: '',
      autoLoginPassword: '',
      debugIncomingCallId: '',
      debugCallerName: '',
      debugCallType: '',
      shareAction: '',
      voipPushCallId: '',
      voipPushCallerName: '',
      voipPushCallType: '',
      voipPushSignalJson: '',
      debugPushWakeJson: ''
    };
  }

  private hasActiveCommand(cmd: EntryAbilityWantCommand): boolean {
    return (
      cmd.callAction.length > 0 ||
      cmd.meetingId.length > 0 ||
      cmd.automationPort > 0 ||
      cmd.autoLoginAccount.length > 0 ||
      cmd.debugIncomingCallId.length > 0 ||
      cmd.shareAction.length > 0 ||
      cmd.voipPushCallId.length > 0 ||
      (cmd.voipPushSignalJson !== undefined && cmd.voipPushSignalJson.length > 0) ||
      (cmd.debugPushWakeJson !== undefined && cmd.debugPushWakeJson.length > 0)
    );
  }

  private isDebugBuildOrProvision(): boolean {
    try {
      const appInfo = this.context.applicationInfo;
      if (appInfo !== undefined && (appInfo.debug === true || appInfo.appProvisionType === 'debug')) {
        return true;
      }
    } catch (_err) {
    }
    try {
      const bInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      );
      if (
        bInfo.appInfo !== undefined &&
        (bInfo.appInfo.debug === true || bInfo.appInfo.appProvisionType === 'debug')
      ) {
        return true;
      }
    } catch (_bErr) {
    }
    return false;
  }

  private extractWantCommand(want: Want): EntryAbilityWantCommand {
    const params: Record<string, Object> | undefined = want.parameters as Record<string, Object> | undefined;
    if (params === undefined) {
      return this.createEmptyWantCommand();
    }

    const isDebug: boolean = this.isDebugBuildOrProvision();
    const selfBundle: string = this.context.abilityInfo !== undefined ? this.context.abilityInfo.bundleName : '';
    const rawCaller = params['ohos.aafwk.param.callerBundleName'];
    const isSelfCaller: boolean = typeof rawCaller === 'string' && selfBundle.length > 0 && rawCaller === selfBundle;
    const callerBundle: string = typeof rawCaller === 'string' ? rawCaller.trim() : '';
    const isTrustedDebugCaller: boolean = isDebug && (
      isSelfCaller || callerBundle.length === 0 || callerBundle === 'com.ohos.shell'
    );

    const rawCallAction = params[WANT_EXTRA_CALL_ACTION];
    const rawCallId = params[WANT_EXTRA_CALL_ID];
    const rawMeetingId = params['meetingId'];
    const rawPort = params['automationPort'];
    const rawSecret = params['automationSecret'];
    const rawReadyFile = params['automationReadyFile'];
    const rawAccount = params['autoLoginAccount'];
    const rawPassword = params['autoLoginPassword'];
    const rawDebugCallId = params['debugIncomingCallId'];
    const rawDebugCaller = params['debugCallerName'];
    const rawDebugCallType = params['debugCallType'];
    const rawDebugPushWake = params['debugPushWake'];
    const rawShareAction = params[WANT_EXTRA_SHARE_ACTION];

    let portNum: number = 0;
    if (isTrustedDebugCaller) {
      if (typeof rawPort === 'number') {
        portNum = rawPort;
      } else if (typeof rawPort === 'string') {
        const parsed: number = Number(rawPort);
        if (!Number.isNaN(parsed)) {
          portNum = parsed;
        }
      }
    }

    return {
      isSelfCaller: isSelfCaller,
      callAction: isSelfCaller && typeof rawCallAction === 'string' ? rawCallAction : '',
      callId: isSelfCaller && typeof rawCallId === 'string' ? rawCallId : '',
      meetingId: typeof rawMeetingId === 'string' ? rawMeetingId : '',
      automationPort: isTrustedDebugCaller ? portNum : 0,
      automationSecret: isTrustedDebugCaller && typeof rawSecret === 'string' ? rawSecret : '',
      automationReadyFile: isTrustedDebugCaller && typeof rawReadyFile === 'string' ? rawReadyFile : '',
      autoLoginAccount: isTrustedDebugCaller && typeof rawAccount === 'string' ? rawAccount : '',
      autoLoginPassword: isTrustedDebugCaller && typeof rawPassword === 'string' ? rawPassword : '',
      debugIncomingCallId: isTrustedDebugCaller && typeof rawDebugCallId === 'string' ? rawDebugCallId : '',
      debugCallerName: isTrustedDebugCaller && typeof rawDebugCaller === 'string' ? rawDebugCaller : '',
      debugCallType: isTrustedDebugCaller && typeof rawDebugCallType === 'string' ? rawDebugCallType : '',
      shareAction: isSelfCaller && typeof rawShareAction === 'string' ? rawShareAction : '',
      voipPushCallId: '',
      voipPushCallerName: '',
      voipPushCallType: '',
      voipPushSignalJson: '',
      debugPushWakeJson: isTrustedDebugCaller && typeof rawDebugPushWake === 'string' ? rawDebugPushWake : ''
    };
  }

  private handleWindowStatusChange(win: window.Window, status: window.WindowStatusType): void {
    if (
      status === window.WindowStatusType.FLOATING ||
      status === window.WindowStatusType.SPLIT_SCREEN ||
      status === window.WindowStatusType.MAXIMIZE
    ) {
      win.setWindowLayoutFullScreen(false).catch(() => {});
      win.setWindowSystemBarEnable(['status', 'navigation']).catch(() => {});
    } else if (status === window.WindowStatusType.FULL_SCREEN && deviceInfo.deviceType !== '2in1') {
      win.setWindowLayoutFullScreen(true).catch(() => {});
    }
    this.updateAvoidAreas(win);
  }

  private updateAvoidAreas(win: window.Window): void {
    try {
      const density: number = Math.max(1, display.getDefaultDisplaySync().densityPixels);
      const sysArea: window.AvoidArea = win.getWindowAvoidArea(window.AvoidAreaType.TYPE_SYSTEM);
      const navArea: window.AvoidArea = win.getWindowAvoidArea(window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR);
      const topVp: number = sysArea.topRect.height / density;
      const bottomVp: number = navArea.bottomRect.height / density;
      CohavoraTheme.setAvoidInsets(topVp, bottomVp);
      const props: window.WindowProperties = win.getWindowProperties();
      if (props.windowRect.width > 0) {
        CohavoraTheme.setWindowWidthVp(props.windowRect.width / density);
      }
    } catch (_err) {
    }
  }

  private updateWindowWidthPx(widthPx: number): void {
    try {
      const density: number = Math.max(1, display.getDefaultDisplaySync().densityPixels);
      if (widthPx > 0) {
        CohavoraTheme.setWindowWidthVp(widthPx / density);
      }
    } catch (_err) {
    }
  }

  onCreate(want: Want, _launchParam: AbilityConstant.LaunchParam): void {
    if (
      this.context.config.colorMode !== undefined &&
      this.context.config.colorMode !== ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET
    ) {
      CohavoraTheme.setSystemDarkMode(
        this.context.config.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK
      );
    }
    PushRegistrationStore.onWakeSignal = (signal: PushWakeSignal): void => {
      if (EntryRuntimeBridge.hasHostListener()) {
        return;
      }
      const pushCmd: EntryAbilityWantCommand = this.createEmptyWantCommand();
      try {
        pushCmd.voipPushSignalJson = JSON.stringify(signal);
      } catch (_jsonErr) {
        pushCmd.voipPushSignalJson = '';
      }
      if (pushCmd.voipPushSignalJson !== undefined && pushCmd.voipPushSignalJson.length > 0) {
        EntryRuntimeBridge.dispatchWantCommand(pushCmd);
      }
    };
    PushRegistrationStore.bindForegroundVoipPush(
      this,
      (callId: string, callerUserId: string, callerName: string, callType: CallType) => {
        const pushCmd: EntryAbilityWantCommand = this.createEmptyWantCommand();
        pushCmd.voipPushCallId = callId;
        pushCmd.voipPushCallerName = callerName;
        pushCmd.voipPushCallerUserId = callerUserId;
        pushCmd.voipPushCallType = callType === CallType.AUDIO
          ? 'audio'
          : (callType === CallType.VIDEO ? 'video' : 'unknown');
        EntryRuntimeBridge.dispatchWantCommand(pushCmd);
      }
    );
    PushRegistrationStore.bindTokenUpdate(this, (token: string) => {
      EntryRuntimeBridge.dispatchPushTokenUpdated(token);
    });
    const cmd: EntryAbilityWantCommand = this.extractWantCommand(want);
    if (this.hasActiveCommand(cmd)) {
      EntryRuntimeBridge.dispatchWantCommand(cmd);
    }
  }

  onNewWant(want: Want, _launchParam: AbilityConstant.LaunchParam): void {
    const cmd: EntryAbilityWantCommand = this.extractWantCommand(want);
    if (this.hasActiveCommand(cmd)) {
      EntryRuntimeBridge.dispatchWantCommand(cmd);
    }
  }

  private async configureMainWindowAsync(windowStage: window.WindowStage): Promise<void> {
    try {
      const win: window.Window = await windowStage.getMainWindow();
      this.mainWindow = win;
      EntryRuntimeBridge.setWindowStage(windowStage, win);
      try {
        win.on('avoidAreaChange', this.avoidAreaHandler);
        win.on('windowSizeChange', this.windowSizeHandler);
        if (deviceInfo.sdkApiVersion >= 20) {
          win.on('windowStatusDidChange', this.windowStatusHandler);
          this.windowStatusListenerBound = true;
        }
      } catch (_err) {
      }
      try {
        display.on('foldStatusChange', this.foldStatusHandler);
        this.foldStatusListenerBound = true;
      } catch (_foldErr) {
      }
      const palette = CohavoraTheme.currentPalette();
      const useImmersiveFullScreen: boolean = deviceInfo.deviceType !== '2in1';
      await Promise.all([
        win.setWindowLayoutFullScreen(useImmersiveFullScreen),
        win.setWindowSystemBarEnable(['status', 'navigation']),
        EntryRuntimeBridge.updateSystemBarAppearance(palette.isDark)
      ]);
      this.updateAvoidAreas(win);
    } catch (_err) {
    }
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    this.windowStageRef = windowStage;
    try {
      windowStage.on('windowStageEvent', this.windowStageEventHandler);
      this.windowStageEventListenerBound = true;
    } catch (_wsErr) {
      this.windowStageEventListenerBound = false;
    }
    EntryRuntimeBridge.setWindowStage(windowStage, null);
    windowStage.loadContent('pages/Index');
    this.configureMainWindowAsync(windowStage);
  }

  onWindowStageDestroy(): void {
    if (this.windowStageEventListenerBound && this.windowStageRef !== null) {
      try {
        this.windowStageRef.off('windowStageEvent', this.windowStageEventHandler);
      } catch (_wsOffErr) {
      }
    }
    this.windowStageEventListenerBound = false;
    this.windowStageRef = null;
    if (this.foldStatusListenerBound) {
      try {
        display.off('foldStatusChange', this.foldStatusHandler);
      } catch (_foldErr) {
      }
      this.foldStatusListenerBound = false;
    }
    if (this.mainWindow !== null) {
      try {
        this.mainWindow.off('avoidAreaChange', this.avoidAreaHandler);
      } catch (_e1) {
      }
      try {
        this.mainWindow.off('windowSizeChange', this.windowSizeHandler);
      } catch (_e2) {
      }
      if (this.windowStatusListenerBound && deviceInfo.sdkApiVersion >= 20) {
        try {
          this.mainWindow.off('windowStatusDidChange', this.windowStatusHandler);
        } catch (_e3) {
        }
      }
      this.windowStatusListenerBound = false;
      this.mainWindow = null;
    }
    EntryRuntimeBridge.setWindowStage(null, null);
  }

  onDestroy(): void {
    PushRegistrationStore.onWakeSignal = null;
    PushRegistrationStore.unbindTokenUpdate();
    PushRegistrationStore.unbindVoipCallUiEvents();
    EntryRuntimeBridge.dispatchAbilityDestroy();
  }

  onForeground(): void {
    EntryRuntimeBridge.dispatchForeground(true);
  }

  onBackground(): void {
    EntryRuntimeBridge.dispatchForeground(false);
  }

  onConfigurationUpdate(newConfig: Configuration): void {
    let hint: string = newConfig.language !== undefined ? newConfig.language : '';
    if (hint.length === 0) {
      try {
        hint = i18n.System.getSystemLanguage();
      } catch (_err) {
        hint = '';
      }
    }
    EntryRuntimeBridge.dispatchSystemLanguageChanged(hint);
    if (
      newConfig.colorMode !== undefined &&
      newConfig.colorMode !== ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET
    ) {
      EntryRuntimeBridge.dispatchSystemColorModeChanged(
        newConfig.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK
      );
    }
  }
}
