// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { Callback, deviceInfo } from '@kit.BasicServicesKit';
import { netBoost, netHandover, netQuality } from '@kit.NetworkBoostKit';
import { CohavoraLogger } from 'core_kernel';

export type HandoverReconnectCallback = (pathTypeChanged: boolean) => void;
export type NetSceneQualityCallback = (scenes: Array<netQuality.NetworkScene>) => void;

/**
 * Integrates @kit.NetworkBoostKit (netBoost, netHandover, netQuality) for
 * conference QoS scene hints, seamless Wi-Fi/Cellular handover reconnects,
 * and API 26 data-flow prioritization without blocking on unsupported devices.
 */
export class MeetingNetworkBoostController {
  private active: boolean = false;
  private currentScene: netQuality.ServiceType = 'voiceConference';
  private listenersBound: boolean = false;
  private onHandoverReconnect: HandoverReconnectCallback = (_changed: boolean) => {};
  private onQualityScene: NetSceneQualityCallback = (_scenes: Array<netQuality.NetworkScene>) => {};

  private readonly handoverHandler: Callback<netHandover.HandoverInfo> =
    (info: netHandover.HandoverInfo) => {
      if (info.handoverComplete === undefined) {
        return;
      }
      if (
        info.handoverComplete.result === netHandover.ErrorResult.ERROR_NONE &&
        !info.handoverComplete.handoverContinue
      ) {
        this.onHandoverReconnect(info.handoverComplete.pathTypeChanged);
      }
    };

  private readonly netSceneHandler: Callback<Array<netQuality.NetworkScene>> =
    (scenes: Array<netQuality.NetworkScene>) => {
      this.onQualityScene(scenes);
    };

  public isActive(): boolean {
    return this.active;
  }

  public activate(
    isVideo: boolean,
    onHandoverReconnect: HandoverReconnectCallback,
    onQualityScene?: NetSceneQualityCallback
  ): void {
    this.onHandoverReconnect = onHandoverReconnect;
    this.onQualityScene = onQualityScene !== undefined
      ? onQualityScene
      : (_scenes: Array<netQuality.NetworkScene>) => {};

    const targetScene: netQuality.ServiceType = isVideo ? 'videoConference' : 'voiceConference';
    const wasActive: boolean = this.active;
    this.active = true;
    this.currentScene = targetScene;

    if (deviceInfo.sdkApiVersion >= 20) {
      try {
        netBoost.setSceneDesc({
          scene: targetScene,
          sceneEvent: wasActive
            ? netBoost.SceneEvent.SCENE_EVENT_UPDATE
            : netBoost.SceneEvent.SCENE_EVENT_ENTER
        });
      } catch (err) {
        CohavoraLogger.warn('NetBoostCtrl', 'setSceneDescActivate', err as Object);
      }
    }

    if (!this.listenersBound && deviceInfo.sdkApiVersion >= 12) {
      try {
        netHandover.on('handoverChange', this.handoverHandler);
      } catch (hErr) {
        CohavoraLogger.warn('NetBoostCtrl', 'onHandoverChange', hErr as Object);
      }
      try {
        netQuality.on('netSceneChange', this.netSceneHandler);
      } catch (qErr) {
        CohavoraLogger.warn('NetBoostCtrl', 'onNetSceneChange', qErr as Object);
      }
      this.listenersBound = true;
    }
  }

  public updateMode(isVideo: boolean): void {
    if (!this.active) {
      return;
    }
    const nextScene: netQuality.ServiceType = isVideo ? 'videoConference' : 'voiceConference';
    if (nextScene === this.currentScene) {
      return;
    }
    this.currentScene = nextScene;
    if (deviceInfo.sdkApiVersion >= 20) {
      try {
        netBoost.setSceneDesc({
          scene: nextScene,
          sceneEvent: netBoost.SceneEvent.SCENE_EVENT_UPDATE
        });
      } catch (err) {
        CohavoraLogger.warn('NetBoostCtrl', 'setSceneDescUpdate', err as Object);
      }
    }
  }

  public reportDataFlow(
    protocol: netBoost.ProtocolType,
    localAddress: netBoost.NetAddress,
    remoteAddress: netBoost.NetAddress,
    isVideo: boolean,
    entering: boolean = true
  ): void {
    if (deviceInfo.sdkApiVersion < 26) {
      return;
    }
    try {
      netBoost.setDataFlowDesc({
        dataFlowInfo: {
          protocol: protocol,
          local: localAddress,
          remote: remoteAddress
        },
        scene: isVideo ? 'videoConference' : 'voiceConference',
        sceneEvent: entering ? netBoost.SceneEvent.SCENE_EVENT_ENTER : netBoost.SceneEvent.SCENE_EVENT_LEAVE,
        expectations: {
          priority: netBoost.PriorityLevel.PRIO_HIGH
        }
      });
    } catch (err) {
      CohavoraLogger.warn('NetBoostCtrl', 'setDataFlowDesc', err as Object);
    }
  }

  public deactivate(): void {
    const wasActive: boolean = this.active;
    this.active = false;
    if (wasActive && deviceInfo.sdkApiVersion >= 20) {
      try {
        netBoost.setSceneDesc({
          scene: this.currentScene,
          sceneEvent: netBoost.SceneEvent.SCENE_EVENT_LEAVE
        });
      } catch (err) {
        CohavoraLogger.warn('NetBoostCtrl', 'setSceneDescLeave', err as Object);
      }
    }
    if (this.listenersBound && deviceInfo.sdkApiVersion >= 12) {
      this.listenersBound = false;
      try {
        netHandover.off('handoverChange', this.handoverHandler);
      } catch (hErr) {
        CohavoraLogger.warn('NetBoostCtrl', 'offHandoverChange', hErr as Object);
      }
      try {
        netQuality.off('netSceneChange', this.netSceneHandler);
      } catch (qErr) {
        CohavoraLogger.warn('NetBoostCtrl', 'offNetSceneChange', qErr as Object);
      }
    }
  }
}