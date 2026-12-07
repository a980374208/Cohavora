// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, NativeEndpointEvaluateResult } from 'core_kernel';
import { AppStrings } from 'core_model';

export enum ServiceEndpointStatus {
  OK = 'ok',
  UNCONFIGURED = 'unconfigured',
  INVALID_URL = 'invalid_url',
  INSECURE_TRANSPORT_BLOCKED = 'insecure_blocked'
}

export class ServiceEndpointEvaluation {
  public readonly status: ServiceEndpointStatus;
  public readonly canonicalUrl: string;
  public readonly scheme: string;
  public readonly host: string;
  public readonly port: number;

  constructor(
    status: ServiceEndpointStatus,
    canonicalUrl: string,
    scheme: string = '',
    host: string = '',
    port: number = -1
  ) {
    this.status = status;
    this.canonicalUrl = canonicalUrl;
    this.scheme = scheme;
    this.host = host;
    this.port = port;
  }

  public isRequestAllowed(): boolean {
    return this.status === ServiceEndpointStatus.OK;
  }

  public getReason(): string {
    switch (this.status) {
      case ServiceEndpointStatus.OK:
        return '';
      case ServiceEndpointStatus.UNCONFIGURED:
        return AppStrings.get('error_invalid_server_url');
      case ServiceEndpointStatus.INSECURE_TRANSPORT_BLOCKED:
        return AppStrings.get('error_cleartext_disallowed');
      default:
        return AppStrings.get('error_invalid_server_url');
    }
  }
}

export class ServiceEndpointPolicy {
  public static evaluate(rawUrl: string, allowInsecureHttp: boolean): ServiceEndpointEvaluation {
    const res: NativeEndpointEvaluateResult = BusinessNativeBridge.endpointEvaluate(
      rawUrl,
      allowInsecureHttp
    );
    if (res.status === 0) {
      return new ServiceEndpointEvaluation(ServiceEndpointStatus.UNCONFIGURED, '');
    }
    if (res.status === 4) {
      return new ServiceEndpointEvaluation(ServiceEndpointStatus.INSECURE_TRANSPORT_BLOCKED, '');
    }
    if ((res.status !== 2 && res.status !== 3) || res.canonicalUrl.length === 0) {
      return new ServiceEndpointEvaluation(ServiceEndpointStatus.INVALID_URL, '');
    }

    const normalized: string = res.canonicalUrl;
    const lower: string = normalized.toLowerCase();
    const scheme: string = lower.startsWith('https://') ? 'https' : 'http';
    const withoutScheme: string = normalized.substring(scheme.length + 3);
    const slashIdx: number = withoutScheme.indexOf('/');
    const authority: string = slashIdx >= 0 ? withoutScheme.substring(0, slashIdx) : withoutScheme;
    if (authority.length === 0) {
      return new ServiceEndpointEvaluation(ServiceEndpointStatus.INVALID_URL, '');
    }

    let host: string = authority;
    let port: number = scheme === 'https' ? 443 : 80;
    const colonIdx: number = authority.lastIndexOf(':');
    if (colonIdx > 0 && !authority.endsWith(']')) {
      const parsedPort: number = Number(authority.substring(colonIdx + 1));
      if (Number.isInteger(parsedPort) && parsedPort > 0 && parsedPort <= 65535) {
        host = authority.substring(0, colonIdx);
        port = parsedPort;
      }
    }

    return new ServiceEndpointEvaluation(
      ServiceEndpointStatus.OK,
      normalized,
      scheme,
      host.toLowerCase(),
      port
    );
  }

  public static isSameOrigin(a: ServiceEndpointEvaluation, b: ServiceEndpointEvaluation): boolean {
    return (
      a.isRequestAllowed() &&
      b.isRequestAllowed() &&
      BusinessNativeBridge.endpointIsSameOrigin(a.canonicalUrl, b.canonicalUrl)
    );
  }
}
