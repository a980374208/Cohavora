// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AbilityStage, Configuration, ConfigurationConstant, errorManager } from '@kit.AbilityKit';
import { JSON, util } from '@kit.ArkTS';
import { i18n } from '@kit.LocalizationKit';
import { hiAppEvent } from '@kit.PerformanceAnalysisKit';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppLanguage,
  AppStrings
} from 'core_model';
import { CohavoraTheme } from 'core_designsystem';
import { KernelInfoProvider, KernelNativeBridge } from 'core_kernel';
import { AppSettingsStore } from 'core_storage';
import { CrashEvidenceStore } from 'core_media';
import { SafeLogRedactor } from 'core_network';
import {
  COHAVORA_APP_FOREGROUND_KEY,
  COHAVORA_STARTUP_READY_KEY,
  EntryRuntimeBridge
} from './EntryRuntimeBridge';

/**
 * Stage AbilityStage orchestrating early cold-start warmup:
 * initializes defaults, preloads NAPI runtime info, CrashEvidenceStore, and AppSettingsStore
 * asynchronously so UI mount reaches ready state cleanly.
 */
export default class CohavoraAbilityStage extends AbilityStage {
  private errorObserverId: number = -1;
  private appEventWatcher: hiAppEvent.Watcher | null = null;
  private crashStore: CrashEvidenceStore | null = null;

  onCreate(): void {
    AppStorage.setOrCreate(COHAVORA_STARTUP_READY_KEY, false);
    AppStorage.setOrCreate(COHAVORA_APP_FOREGROUND_KEY, true);
    const systemDark: boolean =
      this.context.config.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK;
    CohavoraTheme.initDefaults(AppearanceMode.SYSTEM, 0, 0, systemDark);
    CohavoraTheme.setToneResolver((userTone: number, tonePolicy: number, bgRgb: number, meanLuma: number): number => {
      return KernelNativeBridge.resolveEffectiveTone(userTone, tonePolicy, bgRgb, meanLuma);
    });
    this.installFaultWatchers();
    const resMgr = this.context.resourceManager;
    const decoder: util.TextDecoder = util.TextDecoder.create('utf-8', { ignoreBOM: true });
    AppStrings.setRawLocaleLoader((rawFileName: string): Array<Array<string>> | null => {
      let text: string = '';
      try {
        const compressedBytes: Uint8Array = resMgr.getRawFileContentSync(`i18n/${rawFileName}.z`);
        text = KernelNativeBridge.inflateZlibUtf8(compressedBytes);
      } catch (_zErr) {
        text = '';
      }
      if (text.length === 0) {
        try {
          const bytes: Uint8Array = resMgr.getRawFileContentSync(`i18n/${rawFileName}`);
          text = decoder.decodeToString(bytes);
        } catch (_loadErr) {
          return null;
        }
      }
      if (text.length === 0) {
        return null;
      }
      try {
        const parsed: Object | null = JSON.parse(text);
        if (parsed !== null && Array.isArray(parsed)) {
          return parsed as Array<Array<string>>;
        }
      } catch (_parseErr) {
      }
      return null;
    });
    let systemLang: string = '';
    try {
      systemLang = i18n.System.getSystemLanguage();
    } catch (_err) {
      systemLang = '';
    }
    AppStrings.setLanguagePreference(AppLanguage.SYSTEM, systemLang);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
    this.runAsyncWarmup(systemLang);
  }

  private async runAsyncWarmup(systemLang: string): Promise<void> {
    try {
      KernelInfoProvider.getCapabilitiesSummary();
      const settingsStore: AppSettingsStore = AppSettingsStore.getShared(this.context);
      const settings = await settingsStore.load();
      const restoredCustom: boolean = await settingsStore.restorePersistedCustomThemeIfNeeded(
        settings.visualEffectMode
      );
      const effectiveEffect: string =
        settings.visualEffectMode === 'custom' && !restoredCustom ? 'off' : settings.visualEffectMode;
      CohavoraTheme.setVisualEffectMode(effectiveEffect);
      CohavoraTheme.setPanelOpacityDelta(settings.panelOpacityDelta);
      try {
        KernelNativeBridge.setVisualEffectIdlePowerSave(settings.backgroundIdlePowerSave);
      } catch (_fxErr) {
      }
      CohavoraTheme.setAppearanceMode(settings.appearanceMode);
      AppStrings.setLanguagePreference(settings.appLanguage, systemLang);
      AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
      const palette = CohavoraTheme.currentPalette();
      EntryRuntimeBridge.updateSystemBarAppearance(palette.isDark);
    } catch (_err) {
    } finally {
      AppStorage.setOrCreate(COHAVORA_STARTUP_READY_KEY, true);
    }
  }

  private installFaultWatchers(): void {
    const store: CrashEvidenceStore = new CrashEvidenceStore(this.context);
    this.crashStore = store;
    try {
      this.errorObserverId = errorManager.on('error', {
        onUnhandledException: (errMsg: string) => {
          store.record('js_unhandled', 'Unhandled exception', SafeLogRedactor.redactText(errMsg));
        },
        onException: (errObj: Error) => {
          const stack: string = errObj.stack !== undefined ? errObj.stack : '';
          store.record(
            'js_exception',
            SafeLogRedactor.redactText(errObj.name),
            SafeLogRedactor.redactText(`${errObj.message}\n${stack}`)
          );
        }
      });
    } catch (_errMgr) {
      this.errorObserverId = -1;
    }

    try {
      const watcher: hiAppEvent.Watcher = {
        name: 'cohavora_fault_watcher',
        appEventFilters: [
          {
            domain: hiAppEvent.domain.OS,
            names: [hiAppEvent.event.APP_CRASH, hiAppEvent.event.APP_FREEZE]
          }
        ],
        onReceive: (domain: string, appEventGroups: Array<hiAppEvent.AppEventGroup>) => {
          for (let i: number = 0; i < appEventGroups.length; i++) {
            const grp: hiAppEvent.AppEventGroup = appEventGroups[i];
            store.record(
              `os_${grp.name.toLowerCase()}`,
              SafeLogRedactor.redactText(`${domain}:${grp.name} (${grp.appEventInfos.length})`),
              SafeLogRedactor.redactText(JSON.stringify(grp))
            );
          }
        }
      };
      hiAppEvent.addWatcher(watcher);
      this.appEventWatcher = watcher;
    } catch (_hiErr) {
      this.appEventWatcher = null;
    }
  }

  onConfigurationUpdate(newConfig: Configuration): void {
    const langHint: string = newConfig.language !== undefined ? newConfig.language : '';
    EntryRuntimeBridge.dispatchSystemLanguageChanged(langHint);
    if (
      newConfig.colorMode !== undefined &&
      newConfig.colorMode !== ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET
    ) {
      EntryRuntimeBridge.dispatchSystemColorModeChanged(
        newConfig.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK
      );
    }
  }

  onDestroy(): void {
    if (this.errorObserverId >= 0) {
      try {
        errorManager.off('error', this.errorObserverId).catch(() => {});
      } catch (_) {}
      this.errorObserverId = -1;
    }
    if (this.appEventWatcher !== null) {
      try {
        hiAppEvent.removeWatcher(this.appEventWatcher);
      } catch (_) {}
      this.appEventWatcher = null;
    }
  }
}
