// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum AuthMode {
  Account = 'account',
  Register = 'register',
  Guest = 'guest'
}

export interface LoginCallbacks {
  onLogin: (
    account: string,
    password: string,
    serverUrl: string,
    regUrl: string,
    allowHttp: boolean
  ) => void;
  onRegister: (
    account: string,
    nickname: string,
    password: string,
    serverUrl: string,
    regUrl: string,
    allowHttp: boolean
  ) => void;
  onGuestLogin: (nickname: string, serverUrl: string, allowHttp: boolean) => void;
  onResumeSession: () => void;
  onBiometricLogin: () => void;
  onLoginPrefsChange?: (rememberAccount: boolean, autoLogin: boolean) => void;
}

export function createDefaultLoginCallbacks(): LoginCallbacks {
  return {
    onLogin: (
      _account: string,
      _password: string,
      _serverUrl: string,
      _regUrl: string,
      _allowHttp: boolean
    ): void => {},
    onRegister: (
      _account: string,
      _nickname: string,
      _password: string,
      _serverUrl: string,
      _regUrl: string,
      _allowHttp: boolean
    ): void => {},
    onGuestLogin: (_nickname: string, _serverUrl: string, _allowHttp: boolean): void => {},
    onResumeSession: (): void => {},
    onBiometricLogin: (): void => {}
  };
}
