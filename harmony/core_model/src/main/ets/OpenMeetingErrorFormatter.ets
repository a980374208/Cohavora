// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from './AppStrings';

export class OpenMeetingErrorFormatter {
  public static formatByErrorKey(
    errorKey: number,
    statusCode: number,
    errCode: number,
    rawMessage: string
  ): string {
    switch (errorKey) {
      case 2:
      case 3:
        return AppStrings.get('error_invalid_credentials');
      case 4:
      case 5:
        return AppStrings.get('error_unauthorized');
      case 6:
        return AppStrings.get('error_meeting_full');
      case 7:
      case 8:
      case 12:
      case 20:
        return AppStrings.get('error_forbidden');
      case 9:
        return AppStrings.get('error_meeting_not_found');
      case 13:
      case 15:
      case 16:
      case 18:
      case 19:
      case 21:
        return AppStrings.get('error_not_found');
      case 23:
      case 24:
      case 26:
        return AppStrings.get('error_server_internal');
      case 25:
        return AppStrings.get('error_server_unreachable');
      case 30:
        return AppStrings.get('err_account_disabled');
      case 31:
        return AppStrings.get('err_password_changed');
      case 32:
        return AppStrings.get('err_session_revoked');
      case 33:
        return AppStrings.get('err_refresh_token_expired');
      default:
        return OpenMeetingErrorFormatter.format(statusCode, errCode, rawMessage);
    }
  }

  public static format(statusCode: number, errCode: number, rawMessage: string): string {
    if (errCode === 100012) {
      return AppStrings.get('err_account_disabled');
    }
    if (errCode === 100013) {
      return AppStrings.get('err_password_changed');
    }
    if (errCode === 100015) {
      return AppStrings.get('err_refresh_token_expired');
    }
    if (errCode === 100011 || errCode === 100014 || errCode === 100016) {
      return AppStrings.get('err_session_revoked');
    }
    if (
      statusCode === 401 ||
      errCode === 100004 ||
      errCode === 100010 ||
      (errCode >= 1501 && errCode <= 1507)
    ) {
      return AppStrings.get('error_unauthorized');
    }
    if (statusCode === 403 || errCode === 200002 || errCode === 200003) {
      return AppStrings.get('error_forbidden');
    }
    if (statusCode === 404 || errCode === 1004) {
      return AppStrings.get('error_not_found');
    }
    if (statusCode === 408 || statusCode === 504) {
      return AppStrings.get('error_request_timeout');
    }
    if (statusCode >= 500 || errCode === 500 || errCode === 900002 || errCode === 900007) {
      return AppStrings.get('error_server_internal');
    }
    if (errCode === 900004) {
      return AppStrings.get('error_server_unreachable');
    }
    if (errCode === 100002 || errCode === 100003) {
      return AppStrings.get('error_invalid_credentials');
    }
    if (errCode === 20004) {
      return AppStrings.get('error_captcha_required');
    }
    if (errCode === 20005) {
      return AppStrings.get('error_captcha_invalid');
    }
    if (errCode === 20006) {
      return AppStrings.get('error_account_locked');
    }
    if (errCode === 200004) {
      return AppStrings.get('error_meeting_not_found');
    }
    if (errCode === 200001) {
      return AppStrings.get('error_meeting_full');
    }

    const msg: string = rawMessage.trim();
    const lower: string = msg.toLowerCase();
    if (lower.includes('timeout') || lower.includes('timed out')) {
      return AppStrings.get('error_request_timeout');
    }
    if (lower.includes('cleartext')) {
      return AppStrings.get('error_cleartext_disallowed');
    }
    if (lower.includes('redirect')) {
      return AppStrings.get('error_redirect_blocked');
    }
    if (lower.includes('network') || lower.includes('connect') || lower.includes('resolve host')) {
      return AppStrings.get('error_server_unreachable');
    }
    if (errCode !== 0 && msg.length > 0) {
      return AppStrings.format('error_unknown_with_code', errCode, msg);
    }
    if (msg.length > 0) {
      return msg;
    }
    return AppStrings.get('error_network_unavailable');
  }
}
