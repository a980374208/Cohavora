// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Formats raw OpenMeeting backend business error codes and identifiers into localized
 * messages for UI display while leaving [ApiError] transport fields intact.
 */
object OpenMeetingErrorFormatter {

    private fun containsAnyIgnoreCase(text: String, vararg needles: String): Boolean {
        if (text.isBlank()) return false
        return needles.any { text.contains(it, ignoreCase = true) }
    }

    private fun messageForCode(code: Int): String? = when (code) {
        100001, 1102 -> AppStrings.get(S.model_err_account_already_registered)
        100002 -> AppStrings.get(S.model_err_wrong_credentials)
        100003, 1101 -> AppStrings.get(S.model_err_account_not_found)
        100010 -> AppStrings.get(S.model_err_kicked_other_device)
        100012 -> AppStrings.get(S.model_err_account_disabled)
        100013 -> AppStrings.get(S.model_err_password_changed)
        100015 -> AppStrings.get(S.model_err_refresh_token_expired)
        100011, 100014, 100016 -> AppStrings.get(S.model_err_session_revoked)
        100004, in 1501..1507 -> AppStrings.get(S.model_err_session_expired)
        200001 -> AppStrings.get(S.model_err_already_in_meeting_elsewhere)
        200002 -> AppStrings.get(S.model_err_wrong_meeting_password)
        200003 -> AppStrings.get(S.model_err_no_meeting_permission)
        200004 -> AppStrings.get(S.model_err_meeting_ended_or_unavailable)
        200005 -> AppStrings.get(S.model_err_ai_already_online)
        200006 -> AppStrings.get(S.model_err_ai_busy)
        300001 -> AppStrings.get(S.model_err_contact_blocked)
        300002 -> AppStrings.get(S.model_err_contact_request_not_found)
        300003 -> AppStrings.get(S.model_err_contact_request_handled)
        300004 -> AppStrings.get(S.model_err_contact_not_found)
        300005 -> AppStrings.get(S.model_err_department_not_found)
        310001 -> AppStrings.get(S.model_err_call_busy)
        310002 -> AppStrings.get(S.model_err_call_not_found)
        310003 -> AppStrings.get(S.model_err_call_ended)
        310004 -> AppStrings.get(S.model_err_call_permission_denied)
        1004 -> AppStrings.get(S.model_err_record_or_meeting_not_found)
        500 -> AppStrings.get(S.model_err_internal_server)
        900002 -> AppStrings.get(S.model_err_server_database)
        900004 -> AppStrings.get(S.model_err_server_network)
        900007 -> AppStrings.get(S.model_err_server_data)
        else -> null
    }

    fun localizeDetail(error: ApiError): String {
        val raw = error.message.trim()
        if (error.layer == ApiFailureLayer.Policy && raw.isNotEmpty()) {
            return raw
        }

        val code = if (error.businessCode != 0) error.businessCode else error.code
        messageForCode(code)?.let { return it }

        if (error.isTokenExpired || containsAnyIgnoreCase(
                raw,
                "TokenExpiredError",
                "TokenInvalidError",
                "TokenMalformedError",
                "TokenNotValidYetError",
                "TokenUnknownError",
                "TokenKickedError",
                "TokenNotExistError",
                "NotFoundUserTokenErr"
            )
        ) {
            return AppStrings.get(S.model_err_session_expired)
        }

        // Check specific meeting identifiers before shorter auth/generic identifiers.
        return when {
            containsAnyIgnoreCase(raw, "MeetingUserLimitError", "user already in meeting") ->
                AppStrings.get(S.model_err_already_in_meeting_elsewhere)
            containsAnyIgnoreCase(raw, "MeetingPasswordError") ->
                AppStrings.get(S.model_err_wrong_meeting_password)
            containsAnyIgnoreCase(raw, "MeetingAuthCheckError") ->
                AppStrings.get(S.model_err_no_meeting_permission)
            containsAnyIgnoreCase(raw, "MeetingCompleteError", "can not start meeting") ->
                AppStrings.get(S.model_err_meeting_ended_or_unavailable)
            containsAnyIgnoreCase(raw, "MeetingAgentAlreadyOnlineError") ->
                AppStrings.get(S.model_err_ai_already_online)
            containsAnyIgnoreCase(raw, "MeetingAgentClaimBusyError") ->
                AppStrings.get(S.model_err_ai_busy)
            containsAnyIgnoreCase(raw, "RegisteredAlreadyError", "userID repeated", "already registered") ->
                AppStrings.get(S.model_err_account_already_registered)
            containsAnyIgnoreCase(raw, "PasswordErr", "wrong password") ->
                AppStrings.get(S.model_err_wrong_credentials)
            containsAnyIgnoreCase(raw, "NotFoundAccountErr", "UserIDNotFoundError", "not found user") ->
                AppStrings.get(S.model_err_account_not_found)
            containsAnyIgnoreCase(raw, "KickOffMeetingError") ->
                AppStrings.get(S.model_err_kicked_other_device)
            containsAnyIgnoreCase(raw, "ContactBlockedError") ->
                AppStrings.get(S.model_err_contact_blocked)
            containsAnyIgnoreCase(raw, "ContactRequestNotFoundError") ->
                AppStrings.get(S.model_err_contact_request_not_found)
            containsAnyIgnoreCase(raw, "ContactRequestAlreadyHandledError") ->
                AppStrings.get(S.model_err_contact_request_handled)
            containsAnyIgnoreCase(raw, "ContactNotFoundError") ->
                AppStrings.get(S.model_err_contact_not_found)
            containsAnyIgnoreCase(raw, "DepartmentNotFoundError") ->
                AppStrings.get(S.model_err_department_not_found)
            containsAnyIgnoreCase(raw, "CallBusyError") ->
                AppStrings.get(S.model_err_call_busy)
            containsAnyIgnoreCase(raw, "CallNotFoundError") ->
                AppStrings.get(S.model_err_call_not_found)
            containsAnyIgnoreCase(raw, "CallAlreadyEndedError") ->
                AppStrings.get(S.model_err_call_ended)
            containsAnyIgnoreCase(raw, "CallPermissionDeniedError") ->
                AppStrings.get(S.model_err_call_permission_denied)
            containsAnyIgnoreCase(raw, "RecordNotFoundError", "not found room") ->
                AppStrings.get(S.model_err_record_or_meeting_not_found)
            (code == 1001 && raw.isEmpty()) || containsAnyIgnoreCase(raw, "ArgsError") ->
                AppStrings.get(S.model_err_invalid_args)
            containsAnyIgnoreCase(raw, "ServerInternalError") ->
                AppStrings.get(S.model_err_internal_server)
            containsAnyIgnoreCase(raw, "DatabaseError") ->
                AppStrings.get(S.model_err_server_database)
            error.layer == ApiFailureLayer.Business && containsAnyIgnoreCase(raw, "NetworkError") ->
                AppStrings.get(S.model_err_server_network)
            containsAnyIgnoreCase(raw, "DataError") ->
                AppStrings.get(S.model_err_server_data)
            error.layer == ApiFailureLayer.Parse ->
                AppStrings.get(S.model_err_parse_failed)
            else -> raw.ifBlank { AppStrings.get(S.model_err_code_fallback, error.code) }
        }
    }

    fun localizeByErrorKey(errorKey: Int, error: ApiError): String {
        val raw = error.message.trim()
        return when (errorKey) {
            1 -> AppStrings.get(S.model_err_account_already_registered)
            2 -> AppStrings.get(S.model_err_wrong_credentials)
            3 -> AppStrings.get(S.model_err_account_not_found)
            4 -> AppStrings.get(S.model_err_kicked_other_device)
            5 -> AppStrings.get(S.model_err_session_expired)
            6 -> AppStrings.get(S.model_err_already_in_meeting_elsewhere)
            7 -> AppStrings.get(S.model_err_wrong_meeting_password)
            8 -> AppStrings.get(S.model_err_no_meeting_permission)
            9 -> AppStrings.get(S.model_err_meeting_ended_or_unavailable)
            10 -> AppStrings.get(S.model_err_ai_already_online)
            11 -> AppStrings.get(S.model_err_ai_busy)
            12 -> AppStrings.get(S.model_err_contact_blocked)
            13 -> AppStrings.get(S.model_err_contact_request_not_found)
            14 -> AppStrings.get(S.model_err_contact_request_handled)
            15 -> AppStrings.get(S.model_err_contact_not_found)
            16 -> AppStrings.get(S.model_err_department_not_found)
            17 -> AppStrings.get(S.model_err_call_busy)
            18 -> AppStrings.get(S.model_err_call_not_found)
            19 -> AppStrings.get(S.model_err_call_ended)
            20 -> AppStrings.get(S.model_err_call_permission_denied)
            21 -> AppStrings.get(S.model_err_record_or_meeting_not_found)
            22 -> AppStrings.get(S.model_err_invalid_args)
            23 -> AppStrings.get(S.model_err_internal_server)
            24 -> AppStrings.get(S.model_err_server_database)
            25 -> AppStrings.get(S.model_err_server_network)
            26 -> AppStrings.get(S.model_err_server_data)
            27 -> AppStrings.get(S.model_err_parse_failed)
            28 -> raw.ifBlank { AppStrings.get(S.model_err_code_fallback, error.code) }
            30 -> AppStrings.get(S.model_err_account_disabled)
            31 -> AppStrings.get(S.model_err_password_changed)
            32 -> AppStrings.get(S.model_err_session_revoked)
            33 -> AppStrings.get(S.model_err_refresh_token_expired)
            else -> raw.ifBlank { AppStrings.get(S.model_err_code_fallback, error.code) }
        }
    }

    fun formatByErrorKey(prefix: String, errorKey: Int, error: ApiError): String {
        val cleanPrefix = prefix.trim()
        val detail = localizeByErrorKey(errorKey, error)
        return if (cleanPrefix.isEmpty()) detail else AppStrings.get(S.model_error_format, cleanPrefix, detail)
    }

    fun format(prefix: String, error: ApiError): String {
        val cleanPrefix = prefix.trim()
        val detail = localizeDetail(error)
        return if (cleanPrefix.isEmpty()) detail else AppStrings.get(S.model_error_format, cleanPrefix, detail)
    }
}
