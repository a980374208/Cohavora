// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { CohavoraNativeAbiError } from './NativeAbiContract';
import { KernelNativeBridge } from './KernelNativeBridge';

export type AutomationWsCommandHandler = (
  requestId: string,
  method: string,
  paramsJson: string
) => void;

/**
 * Native loopback automation WebSocket server bridge (port 19190 default).
 * Routes incoming native C++ requests to ArkTS command handlers by request token.
 */
export class AutomationWsBridge {
  private handle: number = 0;
  private active: boolean = false;
  private readonly host: string;
  private readonly port: number;
  private readonly secret: string;
  private readonly onCommand: AutomationWsCommandHandler;
  private readonly readyFilePath: string;
  private requestSeq: number = 0;
  private readonly pendingRequests: Map<string, Object> = new Map<string, Object>();

  constructor(
    host: string,
    port: number,
    secret: string,
    onCommand: AutomationWsCommandHandler,
    readyFilePath: string = ''
  ) {
    this.host = host;
    this.port = port;
    this.secret = secret;
    this.onCommand = onCommand;
    this.readyFilePath = readyFilePath;
  }

  public start(): void {
    if (this.handle > 0) {
      return;
    }
    if (this.secret.length === 0) {
      throw new CohavoraNativeAbiError('automationWsStart', 'Automation WS secret must be non-empty.');
    }
    const mod = KernelNativeBridge.requireNativeModule('automationWsCreate');
    if (!mod.automationWsIsSupported()) {
      throw new CohavoraNativeAbiError('automationWsStart', 'Native automation WS is disabled in build.');
    }
    const serverExt: Object | null = mod.automationWsCreate();
    if (serverExt === null) {
      throw new CohavoraNativeAbiError('automationWsCreate', 'Failed to create native automation WS server.');
    }
    this.active = true;
    const startRc: number = mod.automationWsStart(
      serverExt,
      this.port,
      this.secret,
      this.readyFilePath,
      (requestExt: Object, requestType: string, requestDataJson: string): void => {
        if (!this.active || this.handle <= 0) {
          try {
            mod.automationWsCompleteRequest(
              requestExt,
              false,
              503,
              'server_stopped',
              '{"error":"server_stopped"}'
            );
          } catch (_stoppedErr) {}
          return;
        }
        this.requestSeq += 1;
        const reqId: string = `aws_${this.requestSeq}`;
        this.pendingRequests.set(reqId, requestExt);
        try {
          this.onCommand(reqId, requestType, requestDataJson);
        } catch (_cmdErr) {
          const remaining: Object | undefined = this.pendingRequests.get(reqId);
          if (remaining !== undefined) {
            this.pendingRequests.delete(reqId);
            try {
              mod.automationWsCompleteRequest(
                remaining,
                false,
                500,
                'command handler exception',
                '{"error":"command_handler_exception"}'
              );
            } catch (_completeErr) {}
          }
        }
      }
    );
    if (startRc !== 0) {
      this.active = false;
      mod.automationWsDestroy(serverExt);
      KernelNativeBridge.assertStatus('automationWsStart', startRc);
    }
    this.handle = KernelNativeBridge.registerExternalHandle(serverExt);
  }

  public getBoundPort(): number {
    if (this.handle <= 0) {
      return 0;
    }
    const serverExt: Object = KernelNativeBridge.resolveExternalHandle('automationWsBoundPort', this.handle);
    return KernelNativeBridge.requireNativeModule('automationWsBoundPort').automationWsBoundPort(serverExt);
  }

  public publishEvent(subBit: number, eventType: string, eventJson: string = ''): void {
    if (this.handle <= 0) {
      return;
    }
    const serverExt: Object = KernelNativeBridge.resolveExternalHandle('automationWsPublishEvent', this.handle);
    const rc: number = KernelNativeBridge
      .requireNativeModule('automationWsPublishEvent')
      .automationWsPublishEvent(serverExt, subBit, eventType, eventJson.length > 0 ? eventJson : undefined);
    KernelNativeBridge.assertStatus('automationWsPublishEvent', rc);
  }

  public completeRequest(requestId: string, ok: boolean, resultJson: string): void {
    const reqExt: Object | undefined = this.pendingRequests.get(requestId);
    if (reqExt === undefined) {
      return;
    }
    this.pendingRequests.delete(requestId);
    if (!this.active || this.handle <= 0) {
      try {
        KernelNativeBridge
          .requireNativeModule('automationWsCompleteRequest')
          .automationWsCompleteRequest(reqExt, false, 503, 'server_stopped', '{"error":"server_stopped"}');
      } catch (_stoppedErr) {}
      return;
    }
    const rc: number = KernelNativeBridge
      .requireNativeModule('automationWsCompleteRequest')
      .automationWsCompleteRequest(reqExt, ok, ok ? 100 : 500, ok ? '' : 'command failed', resultJson);
    KernelNativeBridge.assertStatus('automationWsCompleteRequest', rc);
  }

  public stop(): void {
    this.active = false;
    this.pendingRequests.forEach((reqExt: Object, _reqId: string) => {
      try {
        KernelNativeBridge
          .requireNativeModule('automationWsCompleteRequest')
          .automationWsCompleteRequest(reqExt, false, 503, 'server_stopped', '{"error":"server_stopped"}');
      } catch (_completeErr) {}
    });
    this.pendingRequests.clear();
    if (this.handle <= 0) {
      return;
    }
    const serverExt: Object | null = KernelNativeBridge.releaseExternalHandle(this.handle);
    this.handle = 0;
    if (serverExt !== null) {
      const mod = KernelNativeBridge.requireNativeModule('automationWsStop');
      mod.automationWsStop(serverExt);
      mod.automationWsDestroy(serverExt);
    }
  }
}
