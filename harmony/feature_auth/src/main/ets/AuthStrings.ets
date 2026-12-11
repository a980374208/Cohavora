// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

const AUTH_ZH: Map<string, string> = new Map<string, string>();
const AUTH_EN: Map<string, string> = new Map<string, string>();

function addAuthStr(key: string, zh: string, en: string): void {
  AUTH_ZH.set(key, zh);
  AUTH_EN.set(key, en);
}

addAuthStr('brand_tagline', '空间音频 · 高清安全协同', 'Spatial Audio · Secure HD Collaboration');
addAuthStr('tab_account', '账号登录', 'Sign In');
addAuthStr('tab_register', '注册账号', 'Register');
addAuthStr('tab_guest', '访客加入', 'Guest');
addAuthStr('resume_title', '恢复加密会话', 'Resume Encrypted Session');
addAuthStr('resume_btn', '恢复', 'Resume');
addAuthStr('account_label', '账号邮箱 / 工号', 'Account Email / ID');
addAuthStr('account_placeholder', '请输入账号、邮箱或手机号', 'Enter account, email, or phone');
addAuthStr('password_label', '登录密码', 'Password');
addAuthStr('password_placeholder', '请输入登录密码', 'Enter your password');
addAuthStr('login_btn', '登录 Cohavora', 'Sign In to Cohavora');
addAuthStr('logging_in_btn', '正在安全登录…', 'Signing In…');
addAuthStr('biometric_btn', '指纹 / 面容一键登录', 'Biometric Quick Sign-In');
addAuthStr('biometric_prompt', '验证身份以恢复 Cohavora 会话', 'Verify identity to unlock Cohavora session');
addAuthStr('biometric_unavailable', '当前设备未启用或未录入生物识别凭据', 'Biometric authentication is unavailable or not enrolled on this device');
addAuthStr('biometric_failed', '生物识别验证未通过，请重试或使用密码登录', 'Biometric verification failed. Please retry or sign in with password.');
addAuthStr('biometric_locked_out', '生物识别尝试次数过多已被锁定，请使用密码登录', 'Biometric authentication is locked out due to too many attempts. Please sign in with password.');
addAuthStr('biometric_timeout', '生物识别验证超时，请重试', 'Biometric verification timed out. Please try again.');
addAuthStr('biometric_card_title', '指纹 / 面容快捷解锁', 'Biometric Quick Unlock');
addAuthStr('biometric_card_badge', '已启用生物识别硬件保护', 'Biometric Protection Active');
addAuthStr('biometric_switch_clear_btn', '切换账号 / 清除本机凭据', 'Switch Account / Clear Credentials');
addAuthStr('reg_account_label', '企业邮箱 / 手机号', 'Work Email / Phone');
addAuthStr('reg_account_placeholder', '请输入新账号或手机号', 'Enter account ID or phone');
addAuthStr('reg_nickname_label', '显示昵称', 'Display Name');
addAuthStr('reg_nickname_placeholder', '参会时展示的名称', 'Name shown in meetings');
addAuthStr('reg_password_label', '设置密码（不少于 6 位）', 'Password (min 6 chars)');
addAuthStr('reg_password_placeholder', '不少于 6 位字符', 'At least 6 characters');
addAuthStr('register_btn', '注册账号', 'Create Account');
addAuthStr('registering_btn', '正在注册…', 'Registering…');
addAuthStr('guest_nickname_label', '访客名称', 'Guest Display Name');
addAuthStr('guest_nickname_placeholder', '请输入参会昵称', 'Enter your name for the meeting');
addAuthStr('guest_hint', '无需注册账号，仅凭昵称即可快速入会或受邀协作。', 'Join meetings immediately as a guest without registering an account.');
addAuthStr('guest_submit_btn', '以访客身份继续', 'Continue as Guest');
addAuthStr('advanced_toggle', '高级服务器设置', 'Advanced Server Configuration');
addAuthStr('server_url_label', '业务服务器 (REST / WS)', 'Business Server (REST / WS)');
addAuthStr('reg_url_label', '注册与鉴权服务', 'Registration / Auth Server');
addAuthStr('allow_http_title', '允许 HTTP 明文调试连接', 'Allow HTTP Cleartext');
addAuthStr('allow_http_subtitle', '仅用于本地回环 / 内网联调，生产请保持关闭', 'Only for local loopback or LAN debugging');
addAuthStr('err_account_empty', '请输入登录账号', 'Please enter your account.');
addAuthStr('err_password_empty', '请输入登录密码', 'Please enter your password.');
addAuthStr('err_reg_nickname_empty', '请输入显示昵称', 'Please enter a display name.');
addAuthStr('err_reg_password_short', '注册密码不能少于 6 位', 'Password must be at least 6 characters.');
addAuthStr('err_guest_nickname_empty', '请输入访客昵称', 'Please enter a guest display name.');
addAuthStr('remember_account', '记住账号', 'Remember account');
addAuthStr('auto_login', '自动恢复登录', 'Auto sign-in');
addAuthStr('footer_security', 'HUKS · AssetStore · TLS 1.3', 'HUKS · AssetStore · TLS 1.3');

export class AuthStrings {
  public static tr(key: string, langCode: string = AppStrings.currentLanguageCode()): string {
    const dict: Map<string, string> = langCode === 'en' ? AUTH_EN : AUTH_ZH;
    const val: string | undefined = dict.get(key);
    if (val !== undefined) {
      return val;
    }
    const fallback: string | undefined = AUTH_EN.get(key);
    return fallback !== undefined ? fallback : key;
  }
}
