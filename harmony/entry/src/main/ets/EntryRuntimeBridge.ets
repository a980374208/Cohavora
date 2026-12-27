// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { window } from '@kit.ArkUI';
import { CohavoraTheme } from 'core_designsystem';
import { MeetingWindowOrientationMode } from 'core_model';

export const COHAVORA_STARTUP_READY_KEY: string = 'cohavora_startup_ready';
export const COHAVORA_APP_FOREGROUND_KEY: string = 'cohavora_app_foreground';

export interface EntryAbilityWantCommand {
  isSelfCaller?: boolean;
  callAction: string;
  callId: string;
  meetingId: string;
  automationPort: number;
  automationSecret: string;
  automationReadyFile: string;
  autoLoginAccount: string;
  autoLoginPassword: string;
  debugIncomingCallId: string;
  debugCallerName: string;
  debugCallType: string;
  shareAction: string;
  voipPushCallId: string;
  voipPushCallerName: string;
  voipPushCallerUserId?: string;
  voipPushCallType: string;
  voipPushSignalJson?: string;
  debugPushWakeJson?: string;
}

export interface EntryHostListener {
  onForegroundChanged: (foreground: boolean) => void;
  onWantCommand: (cmd: EntryAbilityWantCommand) => void;
  onSystemLanguageChanged: (langHint: string) => void;
  onSystemColorModeChanged?: (isDark: boolean) => void;
  onBackPressed: () => boolean;
  onWindowStageAvailable: (stage: window.WindowStage | null) => void;
  onMainWindowVisible?: () => void;
  onPushTokenUpdated: (token: string) => void;
  onHostDestroy?: () => void;
}

/**
 * Coordinates lifecycle signals between EntryAbility / CohavoraAbilityStage and the
 * active AppSessionController + ArkUI root pages without circular module references.
 */
export class EntryRuntimeBridge {
  private static windowStage: window.WindowStage | null = null;
  private static mainWindow: window.Window | null = null;
  private static hostListener: EntryHostListener | null = null;
  private static pendingWantCommands: Array<EntryAbilityWantCommand> = [];
  private static pendingPushToken: string = '';
  private static lastDarkContentBackground: boolean = false;
  private static readonly lightStatusBarOwners: Set<string> = new Set<string>();

  public static hasHostListener(): boolean {
    return EntryRuntimeBridge.hostListener !== null;
  }

  public static setHostListener(listener: EntryHostListener | null): void {
    EntryRuntimeBridge.hostListener = listener;
    if (listener !== null) {
      if (EntryRuntimeBridge.windowStage !== null) {
        listener.onWindowStageAvailable(EntryRuntimeBridge.windowStage);
      }
      while (EntryRuntimeBridge.pendingWantCommands.length > 0) {
        const next: EntryAbilityWantCommand | undefined = EntryRuntimeBridge.pendingWantCommands.shift();
        if (next !== undefined) {
          listener.onWantCommand(next);
        }
      }
      if (EntryRuntimeBridge.pendingPushToken.length > 0) {
        const tok: string = EntryRuntimeBridge.pendingPushToken;
        EntryRuntimeBridge.pendingPushToken = '';
        listener.onPushTokenUpdated(tok);
      }
    }
  }

  public static setWindowStage(stage: window.WindowStage | null, mainWin: window.Window | null): void {
    EntryRuntimeBridge.windowStage = stage;
    EntryRuntimeBridge.mainWindow = mainWin;
    if (EntryRuntimeBridge.hostListener !== null) {
      EntryRuntimeBridge.hostListener.onWindowStageAvailable(stage);
    }
  }

  public static getWindowStage(): window.WindowStage | null {
    return EntryRuntimeBridge.windowStage;
  }

  public static getMainWindow(): window.Window | null {
    return EntryRuntimeBridge.mainWindow;
  }

  public static dispatchForeground(foreground: boolean): void {
    AppStorage.setOrCreate(COHAVORA_APP_FOREGROUND_KEY, foreground);
    if (EntryRuntimeBridge.hostListener !== null) {
      EntryRuntimeBridge.hostListener.onForegroundChanged(foreground);
    }
  }

  public static dispatchMainWindowVisible(): void {
    if (
      EntryRuntimeBridge.hostListener !== null &&
      EntryRuntimeBridge.hostListener.onMainWindowVisible !== undefined
    ) {
      EntryRuntimeBridge.hostListener.onMainWindowVisible();
    }
  }

  public static dispatchWantCommand(cmd: EntryAbilityWantCommand): void {
    if (EntryRuntimeBridge.hostListener !== null) {
      EntryRuntimeBridge.hostListener.onWantCommand(cmd);
    } else {
      EntryRuntimeBridge.pendingWantCommands.push(cmd);
    }
  }

  public static dispatchSystemLanguageChanged(langHint: string): void {
    if (EntryRuntimeBridge.hostListener !== null) {
      EntryRuntimeBridge.hostListener.onSystemLanguageChanged(langHint);
    }
  }

  public static dispatchSystemColorModeChanged(isDark: boolean): void {
    CohavoraTheme.setSystemDarkMode(isDark);
    if (
      EntryRuntimeBridge.hostListener !== null &&
      EntryRuntimeBridge.hostListener.onSystemColorModeChanged !== undefined
    ) {
      EntryRuntimeBridge.hostListener.onSystemColorModeChanged(isDark);
    } else {
      EntryRuntimeBridge.updateSystemBarAppearance(CohavoraTheme.currentPalette().isDark);
    }
  }

  public static dispatchPushTokenUpdated(token: string): void {
    if (token.length === 0) {
      return;
    }
    if (EntryRuntimeBridge.hostListener !== null) {
      EntryRuntimeBridge.hostListener.onPushTokenUpdated(token);
    } else {
      EntryRuntimeBridge.pendingPushToken = token;
    }
  }

  public static handleBackPressed(): boolean {
    if (EntryRuntimeBridge.hostListener !== null) {
      return EntryRuntimeBridge.hostListener.onBackPressed();
    }
    return false;
  }

  public static dispatchAbilityDestroy(): void {
    EntryRuntimeBridge.lightStatusBarOwners.clear();
    if (EntryRuntimeBridge.hostListener !== null && EntryRuntimeBridge.hostListener.onHostDestroy !== undefined) {
      EntryRuntimeBridge.hostListener.onHostDestroy();
    }
  }

  public static async setPrivacyMode(enabled: boolean): Promise<void> {
    if (EntryRuntimeBridge.mainWindow !== null) {
      try {
        await EntryRuntimeBridge.mainWindow.setWindowPrivacyMode(enabled);
      } catch (_err) {
      }
    }
  }

  public static async setKeepScreenOn(enabled: boolean): Promise<void> {
    if (EntryRuntimeBridge.mainWindow !== null) {
      try {
        await EntryRuntimeBridge.mainWindow.setWindowKeepScreenOn(enabled);
      } catch (_err) {
      }
    }
  }

  public static async applyOrientationMode(mode: MeetingWindowOrientationMode): Promise<void> {
    if (EntryRuntimeBridge.mainWindow === null) {
      return;
    }
    let target: window.Orientation = window.Orientation.PORTRAIT;
    if (mode === MeetingWindowOrientationMode.LANDSCAPE_IMMERSIVE) {
      target = window.Orientation.LANDSCAPE;
    } else if (mode === MeetingWindowOrientationMode.AUTO_UNSPECIFIED) {
      target = window.Orientation.UNSPECIFIED;
    }
    try {
      await EntryRuntimeBridge.mainWindow.setPreferredOrientation(target);
    } catch (_err) {
    }
  }

  private static async applyCurrentSystemBarAppearance(): Promise<void> {
    if (EntryRuntimeBridge.mainWindow === null) {
      return;
    }
    const statusDarkBg: boolean =
      EntryRuntimeBridge.lastDarkContentBackground || EntryRuntimeBridge.lightStatusBarOwners.size > 0;
    const statusContentHex: string = statusDarkBg ? '#FFFFFF' : '#0F172A';
    // Keep bottom navigation/indicator bar aligned with the underlying sheet/page theme so light sheets stay legible.
    const navContentHex: string = EntryRuntimeBridge.lastDarkContentBackground ? '#FFFFFF' : '#0F172A';
    try {
      await EntryRuntimeBridge.mainWindow.setWindowSystemBarProperties({
        statusBarColor: '#00000000',
        statusBarContentColor: statusContentHex,
        navigationBarColor: '#00000000',
        navigationBarContentColor: navContentHex
      });
    } catch (_err) {
    }
  }

  public static async updateSystemBarAppearance(darkContentBackground: boolean): Promise<void> {
    EntryRuntimeBridge.lastDarkContentBackground = darkContentBackground;
    await EntryRuntimeBridge.applyCurrentSystemBarAppearance();
  }

  public static async setLightStatusBarOverride(ownerKey: string, enabled: boolean): Promise<void> {
    const key: string = ownerKey.trim();
    if (key.length === 0) {
      return;
    }
    if (enabled) {
      EntryRuntimeBridge.lightStatusBarOwners.add(key);
    } else {
      EntryRuntimeBridge.lightStatusBarOwners.delete(key);
    }
    await EntryRuntimeBridge.applyCurrentSystemBarAppearance();
  }

  public static async setSystemBarVisible(visible: boolean): Promise<void> {
    if (EntryRuntimeBridge.mainWindow === null) {
      return;
    }
    try {
      await EntryRuntimeBridge.mainWindow.setWindowSystemBarEnable(
        visible ? ['status', 'navigation'] : []
      );
    } catch (_err) {
    }
  }
}
