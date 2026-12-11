// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessError } from '@kit.BasicServicesKit';
import { userAuth } from '@kit.UserAuthenticationKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { AuthStrings } from './AuthStrings';

export interface BiometricAuthCallbacks {
  onSuccess: () => void;
  onCanceled: () => void;
  onError: (message: string) => void;
}

export interface BiometricTokenResult {
  status: 'success' | 'canceled' | 'error';
  token: Uint8Array | null;
  errorMessage: string;
}

interface BiometricCapabilitySelection {
  authTypes: Array<userAuth.UserAuthType>;
  trustLevel: userAuth.AuthTrustLevel;
}

export class AuthBiometricHelper {
  private static probeForLevel(level: userAuth.AuthTrustLevel): Array<userAuth.UserAuthType> {
    const types: Array<userAuth.UserAuthType> = [];
    const candidates: Array<userAuth.UserAuthType> = [
      userAuth.UserAuthType.FACE,
      userAuth.UserAuthType.FINGERPRINT
    ];
    for (let i: number = 0; i < candidates.length; i++) {
      const candidate: userAuth.UserAuthType = candidates[i];
      try {
        userAuth.getAvailableStatus(candidate, level);
        types.push(candidate);
      } catch (_err) {
      }
    }
    return types;
  }

  private static resolveAuthCapability(): BiometricCapabilitySelection {
    const atl3Types: Array<userAuth.UserAuthType> = AuthBiometricHelper.probeForLevel(userAuth.AuthTrustLevel.ATL3);
    if (atl3Types.length > 0) {
      return {
        authTypes: atl3Types,
        trustLevel: userAuth.AuthTrustLevel.ATL3
      };
    }
    const atl2Types: Array<userAuth.UserAuthType> = AuthBiometricHelper.probeForLevel(userAuth.AuthTrustLevel.ATL2);
    return {
      authTypes: atl2Types,
      trustLevel: userAuth.AuthTrustLevel.ATL2
    };
  }

  public static getSupportedAuthTypes(): Array<userAuth.UserAuthType> {
    return AuthBiometricHelper.resolveAuthCapability().authTypes;
  }

  public static isDeviceBiometricReady(): boolean {
    return AuthBiometricHelper.resolveAuthCapability().authTypes.length > 0;
  }

  public static authenticateWithChallenge(
    challenge: Uint8Array,
    promptTitle: string,
    langCode: string
  ): Promise<BiometricTokenResult> {
    if (challenge.byteLength === 0) {
      const emptyChallengeResult: BiometricTokenResult = {
        status: 'error',
        token: null,
        errorMessage: AuthStrings.tr('biometric_unavailable', langCode)
      };
      return Promise.resolve(emptyChallengeResult);
    }
    const capability: BiometricCapabilitySelection = AuthBiometricHelper.resolveAuthCapability();
    if (capability.authTypes.length === 0) {
      const unavailableResult: BiometricTokenResult = {
        status: 'error',
        token: null,
        errorMessage: AuthStrings.tr('biometric_unavailable', langCode)
      };
      return Promise.resolve(unavailableResult);
    }
    const authParam: userAuth.AuthParam = {
      challenge: challenge,
      authType: capability.authTypes,
      authTrustLevel: capability.trustLevel
    };
    const widgetParam: userAuth.WidgetParam = {
      title: promptTitle
    };

    return new Promise<BiometricTokenResult>((resolve: (res: BiometricTokenResult) => void) => {
      try {
        const authInstance: userAuth.UserAuthInstance = userAuth.getUserAuthInstance(authParam, widgetParam);
        const listener: userAuth.IAuthCallback = {
          onResult: (result: userAuth.UserAuthResult): void => {
            try {
              authInstance.off('result');
            } catch (_offErr) {
            }
            if (result.result === userAuth.UserAuthResultCode.SUCCESS) {
              resolve({
                status: 'success',
                token: result.token !== undefined ? result.token : null,
                errorMessage: ''
              });
            } else if (
              result.result === userAuth.UserAuthResultCode.CANCELED ||
              result.result === userAuth.UserAuthResultCode.CANCELED_FROM_WIDGET
            ) {
              resolve({
                status: 'canceled',
                token: null,
                errorMessage: ''
              });
            } else if (result.result === userAuth.UserAuthResultCode.LOCKED) {
              resolve({
                status: 'error',
                token: null,
                errorMessage: AuthStrings.tr('biometric_locked_out', langCode)
              });
            } else if (result.result === userAuth.UserAuthResultCode.TIMEOUT) {
              resolve({
                status: 'error',
                token: null,
                errorMessage: AuthStrings.tr('biometric_timeout', langCode)
              });
            } else if (
              result.result === userAuth.UserAuthResultCode.NOT_ENROLLED ||
              result.result === userAuth.UserAuthResultCode.TYPE_NOT_SUPPORT ||
              result.result === userAuth.UserAuthResultCode.TRUST_LEVEL_NOT_SUPPORT
            ) {
              resolve({
                status: 'error',
                token: null,
                errorMessage: AuthStrings.tr('biometric_unavailable', langCode)
              });
            } else {
              resolve({
                status: 'error',
                token: null,
                errorMessage: AuthStrings.tr('biometric_failed', langCode)
              });
            }
          }
        };
        authInstance.on('result', listener);
        authInstance.start();
      } catch (err) {
        const code: number = (err as BusinessError).code ?? 0;
        if (code === userAuth.UserAuthResultCode.CANCELED || code === userAuth.UserAuthResultCode.CANCELED_FROM_WIDGET) {
          resolve({
            status: 'canceled',
            token: null,
            errorMessage: ''
          });
        } else if (code === userAuth.UserAuthResultCode.LOCKED) {
          resolve({
            status: 'error',
            token: null,
            errorMessage: AuthStrings.tr('biometric_locked_out', langCode)
          });
        } else if (code === userAuth.UserAuthResultCode.TIMEOUT) {
          resolve({
            status: 'error',
            token: null,
            errorMessage: AuthStrings.tr('biometric_timeout', langCode)
          });
        } else {
          resolve({
            status: 'error',
            token: null,
            errorMessage: AuthStrings.tr('biometric_unavailable', langCode)
          });
        }
      }
    });
  }

  public static startAuthentication(
    promptTitle: string,
    langCode: string,
    callbacks: BiometricAuthCallbacks
  ): void {
    const challenge: Uint8Array | null = AuthBiometricHelper.generateChallenge();
    if (challenge === null) {
      callbacks.onError(AuthStrings.tr('biometric_unavailable', langCode));
      return;
    }
    AuthBiometricHelper.authenticateWithChallenge(challenge, promptTitle, langCode).then(
      (res: BiometricTokenResult) => {
        if (res.status === 'success') {
          callbacks.onSuccess();
        } else if (res.status === 'canceled') {
          callbacks.onCanceled();
        } else {
          callbacks.onError(res.errorMessage);
        }
      }
    );
  }

  private static generateChallenge(): Uint8Array | null {
    try {
      const random: cryptoFramework.Random = cryptoFramework.createRandom();
      return random.generateRandomSync(16).data;
    } catch (_err) {
      return null;
    }
  }
}
