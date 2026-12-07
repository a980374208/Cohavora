// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AutomationWsBridge } from 'core_kernel';
import { JSON } from '@kit.ArkTS';

export const AUTOMATION_SUB_GENERAL: number = 1;
export const AUTOMATION_SUB_AUTH: number = 2;
export const AUTOMATION_SUB_SESSION_LIFECYCLE: number = 4;
export const AUTOMATION_SUB_TRACKS: number = 8;
export const AUTOMATION_SUB_E2EE: number = 16;

export interface AutomationCommandHandler {
  executeCommand: (method: string, paramsJson: string) => Promise<string>;
}

/**
 * Local loopback WebSocket JSON-RPC host backed by native C++ Boost.Beast server
 * (`AutomationWsBridge`) for deterministic E2E driving on HarmonyOS.
 */
export class AutomationWsHost {
  private bridge: AutomationWsBridge | null = null;
  private activePort: number = 0;
  private activeSecret: string = '';

  public start(
    port: number,
    secret: string,
    handler: AutomationCommandHandler,
    readyFilePath: string = ''
  ): boolean {
    if (port <= 0 || secret.length === 0) {
      return false;
    }
    if (this.bridge !== null && this.activePort === port && this.activeSecret === secret) {
      return true;
    }
    this.stop();
    const bridge: AutomationWsBridge = new AutomationWsBridge(
      '127.0.0.1',
      port,
      secret,
      (requestId: string, method: string, paramsJson: string) => {
        this.handleCommand(bridge, requestId, method, paramsJson, handler);
      },
      readyFilePath
    );
    try {
      bridge.start();
      this.bridge = bridge;
      this.activePort = port;
      this.activeSecret = secret;
      return true;
    } catch (_err) {
      try {
        bridge.stop();
      } catch (_stopErr) {
      }
      return false;
    }
  }

  public isRunning(): boolean {
    return this.bridge !== null;
  }

  public getBoundPort(): number {
    if (this.bridge === null) {
      return 0;
    }
    try {
      return this.bridge.getBoundPort();
    } catch (_err) {
      return this.activePort;
    }
  }

  public publishEvent(subBit: number, eventType: string, eventJson: string = ''): void {
    if (this.bridge === null) {
      return;
    }
    try {
      this.bridge.publishEvent(subBit, eventType, eventJson);
    } catch (_err) {
    }
  }

  private async handleCommand(
    bridge: AutomationWsBridge,
    requestId: string,
    method: string,
    paramsJson: string,
    handler: AutomationCommandHandler
  ): Promise<void> {
    try {
      const resultJson: string = await handler.executeCommand(method, paramsJson);
      bridge.completeRequest(requestId, true, resultJson.length > 0 ? resultJson : '{}');
    } catch (err) {
      const errObj: Record<string, Object> = {};
      errObj['error'] = String(err);
      bridge.completeRequest(requestId, false, JSON.stringify(errObj));
    }
  }

  public stop(): void {
    if (this.bridge !== null) {
      try {
        this.bridge.stop();
      } catch (_err) {
      }
      this.bridge = null;
      this.activePort = 0;
      this.activeSecret = '';
    }
  }
}
