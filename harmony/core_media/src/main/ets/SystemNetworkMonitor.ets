// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { connection } from '@kit.NetworkKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { CohavoraLogger, KernelNetworkPathKind } from 'core_kernel';

const LOG_TAG: string = 'SystemNetworkMonitor';

export type NetworkPathListener = (pathKind: KernelNetworkPathKind, available: boolean) => void;

/**
 * Monitors HarmonyOS default network availability and bearer type via @kit.NetworkKit connection.
 */
export class SystemNetworkMonitor {
  private netConn: connection.NetConnection | null = null;
  private currentPath: KernelNetworkPathKind = KernelNetworkPathKind.NONE;
  private currentNetId: number = -1;
  private available: boolean = true;
  private lastNotifiedPath: KernelNetworkPathKind = KernelNetworkPathKind.NONE;
  private lastNotifiedNetId: number = -1;
  private lastNotifiedAvailable: boolean = true;
  private listeners: Array<NetworkPathListener> = [];

  public start(): void {
    if (this.netConn !== null) {
      return;
    }
    this.refreshInitialState();

    try {
      const conn: connection.NetConnection = connection.createNetConnection();
      this.netConn = conn;
      conn.on('netAvailable', (handle: connection.NetHandle) => {
        this.available = true;
        this.currentNetId = handle.netId;
        this.queryCapabilitiesForHandle(handle);
      });
      conn.on('netCapabilitiesChange', (data: connection.NetCapabilityInfo) => {
        this.available = true;
        if (data.netHandle !== undefined && data.netHandle !== null) {
          this.currentNetId = data.netHandle.netId;
        }
        this.updateFromCaps(data.netCap);
      });
      conn.on('netLost', (_handle: connection.NetHandle) => {
        this.available = false;
        this.currentNetId = -1;
        this.currentPath = KernelNetworkPathKind.NONE;
        this.notify();
      });
      conn.on('netUnavailable', () => {
        this.available = false;
        this.currentNetId = -1;
        this.currentPath = KernelNetworkPathKind.NONE;
        this.notify();
      });
      conn.register((err: BusinessError) => {
        if (err !== undefined && err !== null && err.code !== 0) {
          CohavoraLogger.warn(LOG_TAG, 'start.register', err as Object);
        }
      });
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'start.createNetConnection', err as Object);
    }
  }

  public stop(): void {
    const conn: connection.NetConnection | null = this.netConn;
    this.netConn = null;
    if (conn !== null) {
      try {
        conn.unregister((err: BusinessError) => {
          if (err !== undefined && err !== null && err.code !== 0) {
            CohavoraLogger.debug(LOG_TAG, 'stop.unregister', CohavoraLogger.formatSafeError(err as Object));
          }
        });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.unregisterSync', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public isNetworkAvailable(): boolean {
    return this.available;
  }

  public getCurrentPathKind(): KernelNetworkPathKind {
    return this.currentPath;
  }

  public addListener(listener: NetworkPathListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public removeListener(listener: NetworkPathListener): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  private refreshInitialState(): void {
    try {
      const defaultHandle: connection.NetHandle = connection.getDefaultNetSync();
      if (defaultHandle.netId > 0) {
        this.available = true;
        this.currentNetId = defaultHandle.netId;
        this.queryCapabilitiesForHandle(defaultHandle);
      } else {
        this.available = false;
        this.currentNetId = -1;
        this.currentPath = KernelNetworkPathKind.NONE;
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'refreshInitialState', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private queryCapabilitiesForHandle(handle: connection.NetHandle): void {
    try {
      const caps: connection.NetCapabilities = connection.getNetCapabilitiesSync(handle);
      this.updateFromCaps(caps);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'queryCapabilitiesForHandle', err as Object);
      this.currentPath = KernelNetworkPathKind.OTHER;
      this.notify();
    }
  }

  private updateFromCaps(caps: connection.NetCapabilities): void {
    const bearers: Array<connection.NetBearType> = caps.bearerTypes;
    let nextKind: KernelNetworkPathKind = KernelNetworkPathKind.OTHER;
    if (bearers.indexOf(connection.NetBearType.BEARER_VPN) >= 0) {
      nextKind = KernelNetworkPathKind.VPN;
    } else if (bearers.indexOf(connection.NetBearType.BEARER_ETHERNET) >= 0) {
      nextKind = KernelNetworkPathKind.ETHERNET;
    } else if (bearers.indexOf(connection.NetBearType.BEARER_WIFI) >= 0) {
      nextKind = KernelNetworkPathKind.WIFI;
    } else if (bearers.indexOf(connection.NetBearType.BEARER_CELLULAR) >= 0) {
      nextKind = KernelNetworkPathKind.CELLULAR;
    }
    if (nextKind !== this.currentPath) {
      this.currentPath = nextKind;
    }
    this.notify();
  }

  private notify(): void {
    if (
      this.currentPath === this.lastNotifiedPath &&
      this.available === this.lastNotifiedAvailable &&
      this.currentNetId === this.lastNotifiedNetId
    ) {
      return;
    }
    this.lastNotifiedPath = this.currentPath;
    this.lastNotifiedNetId = this.currentNetId;
    this.lastNotifiedAvailable = this.available;
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](this.currentPath, this.available);
    }
  }
}
