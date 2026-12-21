// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AutomationWsBridge, CohavoraLogger } from 'core_kernel';
import { common } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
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

  public static sanitizeReadyFilePath(rawPath: string, context: common.Context): string {
    const trimmed: string = rawPath.trim();
    if (trimmed.length === 0) {
      return '';
    }
    if (trimmed.indexOf('\0') >= 0 || trimmed.indexOf('\\') >= 0) {
      CohavoraLogger.warn('AutomationWsHost', 'rejectReadyFile.invalidChars', 'rejected unsafe path');
      return '';
    }
    const normalized: string = trimmed.replace(/\/+/g, '/');
    const segments: Array<string> = normalized.split('/');
    for (let i: number = 0; i < segments.length; i++) {
      if (segments[i] === '..' || segments[i] === '.') {
        CohavoraLogger.warn('AutomationWsHost', 'rejectReadyFile.traversal', 'rejected path traversal');
        return '';
      }
    }
    const filesRoot: string = context.filesDir.replace(/\/+$/, '');
    const cacheRoot: string = context.cacheDir.replace(/\/+$/, '');
    const insideFiles: boolean = filesRoot.length > 0 && normalized.startsWith(`${filesRoot}/`);
    const insideCache: boolean = cacheRoot.length > 0 && normalized.startsWith(`${cacheRoot}/`);
    if (!insideFiles && !insideCache) {
      CohavoraLogger.warn('AutomationWsHost', 'rejectReadyFile.outsideSandbox', 'rejected path outside filesDir/cacheDir');
      return '';
    }
    return normalized;
  }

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

  private formatCommandError(err: Object | string | undefined): string {
    if (err === undefined || err === null) {
      return 'empty error';
    }
    if (typeof err === 'string') {
      return err.trim().length > 0 ? err.trim() : 'empty error';
    }
    if (err instanceof Error) {
      const name: string = err.name.trim();
      const msg: string = err.message.trim();
      if (name.length > 0 && msg.length > 0) {
        return `${name}: ${msg}`;
      }
      return msg.length > 0 ? msg : (name.length > 0 ? name : 'Error');
    }
    if (typeof err === 'object') {
      const bErr: BusinessError = err as BusinessError;
      const hasCode: boolean = typeof bErr.code === 'number';
      const hasMsg: boolean = typeof bErr.message === 'string' && bErr.message.trim().length > 0;
      if (hasCode && hasMsg) {
        return `code=${bErr.code} ${bErr.message.trim()}`;
      }
      if (hasCode) {
        return `code=${bErr.code}`;
      }
      if (hasMsg) {
        return bErr.message.trim();
      }
    }
    try {
      const text: string = String(err);
      return text === '[object Object]' ? 'unstructured error object' : text;
    } catch (_strErr) {
      return 'unstructured error object';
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
      errObj['error'] = this.formatCommandError(err as Object);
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
