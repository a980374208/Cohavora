// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { audio } from '@kit.AudioKit';
import { deviceInfo } from '@kit.BasicServicesKit';
import { CohavoraLogger, KernelNativeBridge } from 'core_kernel';
import { AppStrings } from 'core_model';

const LOG_TAG: string = 'OhosAudioRoute';

export enum AudioRouteKind {
  SYSTEM_DEFAULT = 'system_default',
  SPEAKER = 'speaker',
  EARPIECE = 'earpiece',
  BLUETOOTH = 'bluetooth',
  NEARLINK = 'nearlink',
  WIRED_HEADSET = 'wired_headset',
  USB_AUDIO = 'usb_audio'
}

export interface AudioRouteEndpoint {
  kind: AudioRouteKind;
  label: string;
  deviceId: number;
  selected: boolean;
}

export type AudioRouteChangeListener = (
  activeRoute: AudioRouteKind,
  routes: Array<AudioRouteEndpoint>
) => void;

export function resolveOhosDefaultOutputDevice(
  route: AudioRouteKind,
  preferredSpeakerDefault: boolean,
  supportsEarpiece: boolean
): audio.DeviceType {
  if (route === AudioRouteKind.EARPIECE) {
    return supportsEarpiece ? audio.DeviceType.EARPIECE : audio.DeviceType.SPEAKER;
  }
  if (route === AudioRouteKind.SPEAKER) {
    return audio.DeviceType.SPEAKER;
  }
  const wantEarpiece: boolean = !preferredSpeakerDefault && supportsEarpiece;
  return wantEarpiece ? audio.DeviceType.EARPIECE : audio.DeviceType.SPEAKER;
}

/**
 * HarmonyOS audio communication routing controller backed by @kit.AudioKit AudioSessionManager & AudioRoutingManager.
 */
export class OhosAudioRouteController {
  private routingManager: audio.AudioRoutingManager | null = null;
  private sessionManager: audio.AudioSessionManager | null = null;
  private activeRoute: AudioRouteKind = AudioRouteKind.SYSTEM_DEFAULT;
  private followSystem: boolean = true;
  private preferredSpeakerDefault: boolean = true;
  private outputMuted: boolean = false;
  private listeners: Array<AudioRouteChangeListener> = [];
  private outputListenerBound: boolean = false;
  private inputListenerBound: boolean = false;
  private availableListenerBound: boolean = false;

  private readonly onCurrentOutputDeviceChanged = (ev: audio.CurrentOutputDeviceChangedEvent): void => {
    if (ev.devices.length > 0) {
      const mapped: AudioRouteKind | null = this.mapDeviceType(ev.devices[0].deviceType);
      if (mapped !== null && !this.followSystem) {
        this.activeRoute = mapped;
      }
    }
    this.notify();
  };

  private readonly onCurrentInputDeviceChanged = (_ev: audio.CurrentInputDeviceChangedEvent): void => {
    this.notify();
  };

  private readonly onAvailableDeviceChange = (_action: audio.DeviceChangeAction): void => {
    this.syncPreferredOutputDevice();
  };

  public async start(defaultSpeaker: boolean = true): Promise<void> {
    this.preferredSpeakerDefault = defaultSpeaker;
    try {
      const manager: audio.AudioManager = audio.getAudioManager();
      const routing: audio.AudioRoutingManager = manager.getRoutingManager();
      const session: audio.AudioSessionManager = manager.getSessionManager();
      this.routingManager = routing;
      this.sessionManager = session;

      if (deviceInfo.sdkApiVersion >= 26) {
        try {
          routing.declareDeviceTypesCompatibility([
            audio.DeviceType.NEARLINK,
            audio.DeviceType.HEARING_AID
          ]);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'declareDeviceTypesCompatibility', CohavoraLogger.formatSafeError(err as Object));
        }
      }

      if (!this.outputListenerBound) {
        this.outputListenerBound = true;
        session.on('currentOutputDeviceChanged', this.onCurrentOutputDeviceChanged);
      }
      if (!this.availableListenerBound) {
        this.availableListenerBound = true;
        routing.on('availableDeviceChange', audio.DeviceUsage.CALL_OUTPUT_DEVICES, this.onAvailableDeviceChange);
      }
      if (deviceInfo.sdkApiVersion >= 21 && !this.inputListenerBound) {
        this.inputListenerBound = true;
        session.on('currentInputDeviceChanged', this.onCurrentInputDeviceChanged);
      }

      if (this.followSystem) {
        this.activeRoute = AudioRouteKind.SYSTEM_DEFAULT;
        await this.applySessionDefaultDeviceAsync(this.resolveSystemDefaultDeviceType());
        this.notify();
      } else {
        await this.setSpeakerphoneOn(defaultSpeaker);
        this.syncPreferredOutputDevice();
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'start', err as Object);
    }
  }

  private mapDeviceType(deviceType: audio.DeviceType): AudioRouteKind | null {
    if (
      deviceType === audio.DeviceType.BLUETOOTH_SCO ||
      deviceType === audio.DeviceType.BLUETOOTH_A2DP
    ) {
      return AudioRouteKind.BLUETOOTH;
    }
    if (deviceType === audio.DeviceType.NEARLINK) {
      return AudioRouteKind.NEARLINK;
    }
    if (
      deviceType === audio.DeviceType.USB_HEADSET ||
      deviceType === audio.DeviceType.USB_DEVICE
    ) {
      return AudioRouteKind.USB_AUDIO;
    }
    if (
      deviceType === audio.DeviceType.WIRED_HEADSET ||
      deviceType === audio.DeviceType.WIRED_HEADPHONES
    ) {
      return AudioRouteKind.WIRED_HEADSET;
    }
    if (deviceType === audio.DeviceType.EARPIECE) {
      return AudioRouteKind.EARPIECE;
    }
    if (deviceType === audio.DeviceType.SPEAKER) {
      return AudioRouteKind.SPEAKER;
    }
    return null;
  }

  private deviceSupportsEarpiece(): boolean {
    if (this.routingManager !== null) {
      try {
        const descriptors: audio.AudioDeviceDescriptors =
          this.routingManager.getAvailableDevices(audio.DeviceUsage.CALL_OUTPUT_DEVICES);
        for (let i: number = 0; i < descriptors.length; i++) {
          if (descriptors[i].deviceType === audio.DeviceType.EARPIECE) {
            return true;
          }
        }
        return false;
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'deviceSupportsEarpiece', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    const dtype: string = deviceInfo.deviceType;
    return dtype !== 'tablet' && dtype !== '2in1' && dtype !== 'pc' && dtype !== 'tv';
  }

  public syncPreferredOutputDevice(): void {
    if (this.sessionManager === null && this.routingManager === null) {
      this.notify();
      return;
    }
    if (this.followSystem) {
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
      this.notify();
      return;
    }
    const routes: Array<AudioRouteEndpoint> = this.listAvailableRoutes();
    let hasNearlink: boolean = false;
    let hasBt: boolean = false;
    let hasUsb: boolean = false;
    let hasWired: boolean = false;
    let hasEarpiece: boolean = false;
    for (let i: number = 0; i < routes.length; i++) {
      const k: AudioRouteKind = routes[i].kind;
      if (k === AudioRouteKind.NEARLINK) hasNearlink = true;
      else if (k === AudioRouteKind.BLUETOOTH) hasBt = true;
      else if (k === AudioRouteKind.USB_AUDIO) hasUsb = true;
      else if (k === AudioRouteKind.WIRED_HEADSET) hasWired = true;
      else if (k === AudioRouteKind.EARPIECE) hasEarpiece = true;
    }

    if (hasNearlink) {
      this.activeRoute = AudioRouteKind.NEARLINK;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
    } else if (hasBt) {
      this.activeRoute = AudioRouteKind.BLUETOOTH;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
    } else if (hasUsb) {
      this.activeRoute = AudioRouteKind.USB_AUDIO;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
    } else if (hasWired) {
      this.activeRoute = AudioRouteKind.WIRED_HEADSET;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
    } else if (
      this.activeRoute === AudioRouteKind.NEARLINK ||
      this.activeRoute === AudioRouteKind.BLUETOOTH ||
      this.activeRoute === AudioRouteKind.USB_AUDIO ||
      this.activeRoute === AudioRouteKind.WIRED_HEADSET ||
      (this.activeRoute === AudioRouteKind.EARPIECE && !hasEarpiece)
    ) {
      const wantEarpiece: boolean = !this.preferredSpeakerDefault && hasEarpiece;
      this.activeRoute = wantEarpiece ? AudioRouteKind.EARPIECE : AudioRouteKind.SPEAKER;
      this.applySessionDefaultDevice(wantEarpiece ? audio.DeviceType.EARPIECE : audio.DeviceType.SPEAKER);
    }
    this.notify();
  }

  private resolveSystemDefaultDeviceType(): audio.DeviceType {
    return resolveOhosDefaultOutputDevice(
      AudioRouteKind.SYSTEM_DEFAULT,
      this.preferredSpeakerDefault,
      this.deviceSupportsEarpiece()
    );
  }

  public setPreferredSpeakerDefault(enabled: boolean): void {
    this.preferredSpeakerDefault = enabled;
    const isExternal: boolean =
      this.activeRoute === AudioRouteKind.NEARLINK ||
      this.activeRoute === AudioRouteKind.BLUETOOTH ||
      this.activeRoute === AudioRouteKind.USB_AUDIO ||
      this.activeRoute === AudioRouteKind.WIRED_HEADSET;
    if (this.followSystem || isExternal) {
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
      this.notify();
    }
  }

  public resolvePreferredOutputDeviceType(): audio.DeviceType {
    return resolveOhosDefaultOutputDevice(
      this.activeRoute,
      this.preferredSpeakerDefault,
      this.deviceSupportsEarpiece()
    );
  }

  private async applySessionDefaultDeviceAsync(deviceType: audio.DeviceType): Promise<void> {
    if (this.sessionManager === null) {
      return;
    }
    try {
      await this.sessionManager.setDefaultOutputDevice(deviceType);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'applyDefaultDevice.await', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private applySessionDefaultDevice(deviceType: audio.DeviceType): void {
    if (this.sessionManager === null) {
      return;
    }
    try {
      this.sessionManager.setDefaultOutputDevice(deviceType).catch((err: Object): void => {
        CohavoraLogger.debug(LOG_TAG, 'applyDefaultDevice.async', CohavoraLogger.formatSafeError(err));
      });
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'applyDefaultDevice', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  public isAudioOutputMuted(): boolean {
    return this.outputMuted;
  }

  public setAudioOutputMuted(roomHandle: number, muted: boolean): void {
    this.outputMuted = muted;
    if (roomHandle > 0) {
      try {
        KernelNativeBridge.roomSetAudioOutputMuted(roomHandle, muted);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'setAudioOutputMuted', err as Object);
      }
    }
  }

  public stop(): void {
    const sm: audio.AudioSessionManager | null = this.sessionManager;
    const rm: audio.AudioRoutingManager | null = this.routingManager;
    this.sessionManager = null;
    this.routingManager = null;

    if (sm !== null) {
      if (this.outputListenerBound) {
        try {
          sm.off('currentOutputDeviceChanged', this.onCurrentOutputDeviceChanged);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'stop.offOutputChanged', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (this.inputListenerBound) {
        try {
          sm.off('currentInputDeviceChanged', this.onCurrentInputDeviceChanged);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'stop.offInputChanged', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
    if (rm !== null && this.availableListenerBound) {
      try {
        rm.off('availableDeviceChange', this.onAvailableDeviceChange);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.offAvailableDevice', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.outputListenerBound = false;
    this.inputListenerBound = false;
    this.availableListenerBound = false;
  }

  public async setSpeakerphoneOn(enabled: boolean): Promise<void> {
    this.followSystem = false;
    const allowEarpiece: boolean = !enabled && this.deviceSupportsEarpiece();
    this.activeRoute = allowEarpiece ? AudioRouteKind.EARPIECE : AudioRouteKind.SPEAKER;
    if (this.sessionManager !== null) {
      try {
        await this.sessionManager.setDefaultOutputDevice(
          allowEarpiece ? audio.DeviceType.EARPIECE : audio.DeviceType.SPEAKER
        );
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setSpeakerphoneOn', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.notify();
  }

  public getActiveRoute(): AudioRouteKind {
    return this.activeRoute;
  }

  public listAvailableRoutes(): Array<AudioRouteEndpoint> {
    const out: Array<AudioRouteEndpoint> = [
      {
        kind: AudioRouteKind.SYSTEM_DEFAULT,
        label: AppStrings.get('media_route_system_default'),
        deviceId: 0,
        selected: this.activeRoute === AudioRouteKind.SYSTEM_DEFAULT
      },
      {
        kind: AudioRouteKind.SPEAKER,
        label: AppStrings.get('media_route_speaker'),
        deviceId: 2,
        selected: this.activeRoute === AudioRouteKind.SPEAKER
      }
    ];
    let hasEarpiece: boolean = this.deviceSupportsEarpiece();
    let seenBt: boolean = false;
    let seenNearlink: boolean = false;
    let seenWired: boolean = false;
    let seenUsb: boolean = false;

    if (this.routingManager !== null) {
      try {
        const descriptors: audio.AudioDeviceDescriptors =
          this.routingManager.getAvailableDevices(audio.DeviceUsage.CALL_OUTPUT_DEVICES);
        for (let i: number = 0; i < descriptors.length; i++) {
          const d: audio.AudioDeviceDescriptor = descriptors[i];
          if (d.deviceType === audio.DeviceType.EARPIECE) {
            hasEarpiece = true;
          } else if (
            !seenNearlink &&
            d.deviceType === audio.DeviceType.NEARLINK
          ) {
            seenNearlink = true;
            out.push({
              kind: AudioRouteKind.NEARLINK,
              label: d.name.length > 0 ? d.name : AppStrings.get('media_route_nearlink'),
              deviceId: d.id,
              selected: this.activeRoute === AudioRouteKind.NEARLINK
            });
          } else if (
            !seenBt &&
            (d.deviceType === audio.DeviceType.BLUETOOTH_SCO ||
              d.deviceType === audio.DeviceType.BLUETOOTH_A2DP)
          ) {
            seenBt = true;
            out.push({
              kind: AudioRouteKind.BLUETOOTH,
              label: d.name.length > 0 ? d.name : AppStrings.get('media_route_bluetooth'),
              deviceId: d.id,
              selected: this.activeRoute === AudioRouteKind.BLUETOOTH
            });
          } else if (
            !seenUsb &&
            (d.deviceType === audio.DeviceType.USB_HEADSET ||
              d.deviceType === audio.DeviceType.USB_DEVICE)
          ) {
            seenUsb = true;
            out.push({
              kind: AudioRouteKind.USB_AUDIO,
              label: d.name.length > 0 ? d.name : AppStrings.get('media_route_usb'),
              deviceId: d.id,
              selected: this.activeRoute === AudioRouteKind.USB_AUDIO
            });
          } else if (
            !seenWired &&
            (d.deviceType === audio.DeviceType.WIRED_HEADSET ||
              d.deviceType === audio.DeviceType.WIRED_HEADPHONES)
          ) {
            seenWired = true;
            out.push({
              kind: AudioRouteKind.WIRED_HEADSET,
              label: d.name.length > 0 ? d.name : AppStrings.get('media_route_wired'),
              deviceId: d.id,
              selected: this.activeRoute === AudioRouteKind.WIRED_HEADSET
            });
          }
        }
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'listAvailableRoutes', err as Object);
      }
    }

    if (hasEarpiece) {
      out.splice(2, 0, {
        kind: AudioRouteKind.EARPIECE,
        label: AppStrings.get('media_route_earpiece'),
        deviceId: 1,
        selected: this.activeRoute === AudioRouteKind.EARPIECE
      });
    }
    return out;
  }

  public selectRoute(kind: AudioRouteKind): void {
    if (kind === AudioRouteKind.SYSTEM_DEFAULT) {
      this.followSystem = true;
      this.activeRoute = AudioRouteKind.SYSTEM_DEFAULT;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
      this.notify();
    } else if (kind === AudioRouteKind.SPEAKER) {
      this.setSpeakerphoneOn(true).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'selectRoute.speaker', err);
      });
    } else if (kind === AudioRouteKind.EARPIECE) {
      this.setSpeakerphoneOn(false).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'selectRoute.earpiece', err);
      });
    } else {
      this.followSystem = false;
      this.activeRoute = kind;
      this.applySessionDefaultDevice(this.resolveSystemDefaultDeviceType());
      this.notify();
    }
  }

  public addListener(listener: AudioRouteChangeListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public removeListener(listener: AudioRouteChangeListener): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  private notify(): void {
    const routes: Array<AudioRouteEndpoint> = this.listAvailableRoutes();
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](this.activeRoute, routes);
    }
  }
}
