// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/http_types.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QString>
#include <initializer_list>

namespace OpenMeeting {

namespace detail {

inline bool containsAnyInsensitive(const QString &haystack, std::initializer_list<const char *> needles) {
    if (haystack.isEmpty()) {
        return false;
    }
    for (const char *needle : needles) {
        if (haystack.contains(QLatin1String(needle), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

inline QString localizedMessageForBusinessCode(int code) {
    switch (code) {
    case 100001:
    case 1102:
        return QCoreApplication::translate("MeetingUI", "This account is already registered.");
    case 100002:
        return QCoreApplication::translate("MeetingUI", "Incorrect account or password.");
    case 100003:
    case 1101:
        return QCoreApplication::translate("MeetingUI", "Account not found.");
    case 100010:
        return QCoreApplication::translate("MeetingUI", "Your account signed in on another device. Please sign in again.");
    case 100004:
    case 1501:
    case 1502:
    case 1503:
    case 1504:
    case 1505:
    case 1506:
    case 1507:
        return QCoreApplication::translate("MeetingUI", "Your sign-in session has expired. Please sign in again.");
    case 200001:
        return QCoreApplication::translate("MeetingUI", "This account is already in a meeting. Leave the other session or use another account.");
    case 200002:
        return QCoreApplication::translate("MeetingUI", "Incorrect meeting password.");
    case 200003:
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this meeting.");
    case 200004:
        return QCoreApplication::translate("MeetingUI", "This meeting has ended or is unavailable on the current server. Verify the meeting ID and server address.");
    case 200005:
        return QCoreApplication::translate("MeetingUI", "An AI assistant is already active in this meeting.");
    case 200006:
        return QCoreApplication::translate("MeetingUI", "The AI assistant is busy. Please try again shortly.");
    case 300001:
        return QCoreApplication::translate("MeetingUI", "Unable to reach this user right now.");
    case 300002:
        return QCoreApplication::translate("MeetingUI", "Contact request not found.");
    case 300003:
        return QCoreApplication::translate("MeetingUI", "This contact request has already been handled.");
    case 300004:
        return QCoreApplication::translate("MeetingUI", "Contact not found.");
    case 300005:
        return QCoreApplication::translate("MeetingUI", "Department not found.");
    case 310001:
        return QCoreApplication::translate("MeetingUI", "The contact is currently busy or in another meeting.");
    case 310002:
        return QCoreApplication::translate("MeetingUI", "The call was not found or has expired.");
    case 310003:
        return QCoreApplication::translate("MeetingUI", "The call has already ended.");
    case 310004:
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this call.");
    case 1004:
        return QCoreApplication::translate("MeetingUI", "The requested record or meeting was not found on the current server.");
    case 500:
        return QCoreApplication::translate("MeetingUI", "Server internal error. Please try again later.");
    case 900002:
        return QCoreApplication::translate("MeetingUI", "Server database error. Please try again later.");
    case 900004:
        return QCoreApplication::translate("MeetingUI", "Server network error. Please try again later.");
    case 900007:
        return QCoreApplication::translate("MeetingUI", "Invalid server data. Please try again later.");
    default:
        return {};
    }
}

} // namespace detail

/// Translates raw OpenMeeting backend business codes and error identifiers for UI display
/// without mutating HttpError::message at the HTTP transport/protocol layer.
inline QString localizedServerErrorMessage(const HttpError &err, const QString &fallback = QString()) {
    const QString raw = err.message.trimmed();
    if (err.failureLayer == HttpFailureLayer::Policy && !raw.isEmpty()) {
        return raw;
    }

    const int code = err.businessCode != 0 ? err.businessCode : err.code;
    if (const QString byCode = detail::localizedMessageForBusinessCode(code); !byCode.isEmpty()) {
        return byCode;
    }

    if (err.isTokenExpired() || detail::containsAnyInsensitive(raw, {
            "TokenExpiredError", "TokenInvalidError", "TokenMalformedError",
            "TokenNotValidYetError", "TokenUnknownError", "TokenKickedError",
            "TokenNotExistError", "NotFoundUserTokenErr"})) {
        return QCoreApplication::translate("MeetingUI", "Your sign-in session has expired. Please sign in again.");
    }

    // Check specific meeting identifiers before shorter auth/generic identifiers.
    if (detail::containsAnyInsensitive(raw, {"MeetingUserLimitError", "user already in meeting"})) {
        return QCoreApplication::translate("MeetingUI", "This account is already in a meeting. Leave the other session or use another account.");
    }
    if (detail::containsAnyInsensitive(raw, {"MeetingPasswordError"})) {
        return QCoreApplication::translate("MeetingUI", "Incorrect meeting password.");
    }
    if (detail::containsAnyInsensitive(raw, {"MeetingAuthCheckError"})) {
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this meeting.");
    }
    if (detail::containsAnyInsensitive(raw, {"MeetingCompleteError", "can not start meeting"})) {
        return QCoreApplication::translate("MeetingUI", "This meeting has ended or is unavailable on the current server. Verify the meeting ID and server address.");
    }
    if (detail::containsAnyInsensitive(raw, {"MeetingAgentAlreadyOnlineError"})) {
        return QCoreApplication::translate("MeetingUI", "An AI assistant is already active in this meeting.");
    }
    if (detail::containsAnyInsensitive(raw, {"MeetingAgentClaimBusyError"})) {
        return QCoreApplication::translate("MeetingUI", "The AI assistant is busy. Please try again shortly.");
    }

    if (detail::containsAnyInsensitive(raw, {"RegisteredAlreadyError", "userID repeated", "already registered"})) {
        return QCoreApplication::translate("MeetingUI", "This account is already registered.");
    }
    if (detail::containsAnyInsensitive(raw, {"PasswordErr", "wrong password"})) {
        return QCoreApplication::translate("MeetingUI", "Incorrect account or password.");
    }
    if (detail::containsAnyInsensitive(raw, {"NotFoundAccountErr", "UserIDNotFoundError", "not found user"})) {
        return QCoreApplication::translate("MeetingUI", "Account not found.");
    }
    if (detail::containsAnyInsensitive(raw, {"KickOffMeetingError"})) {
        return QCoreApplication::translate("MeetingUI", "Your account signed in on another device. Please sign in again.");
    }

    if (detail::containsAnyInsensitive(raw, {"ContactBlockedError"})) {
        return QCoreApplication::translate("MeetingUI", "Unable to reach this user right now.");
    }
    if (detail::containsAnyInsensitive(raw, {"ContactRequestNotFoundError"})) {
        return QCoreApplication::translate("MeetingUI", "Contact request not found.");
    }
    if (detail::containsAnyInsensitive(raw, {"ContactRequestAlreadyHandledError"})) {
        return QCoreApplication::translate("MeetingUI", "This contact request has already been handled.");
    }
    if (detail::containsAnyInsensitive(raw, {"ContactNotFoundError"})) {
        return QCoreApplication::translate("MeetingUI", "Contact not found.");
    }
    if (detail::containsAnyInsensitive(raw, {"DepartmentNotFoundError"})) {
        return QCoreApplication::translate("MeetingUI", "Department not found.");
    }

    if (detail::containsAnyInsensitive(raw, {"CallBusyError"})) {
        return QCoreApplication::translate("MeetingUI", "The contact is currently busy or in another meeting.");
    }
    if (detail::containsAnyInsensitive(raw, {"CallNotFoundError"})) {
        return QCoreApplication::translate("MeetingUI", "The call was not found or has expired.");
    }
    if (detail::containsAnyInsensitive(raw, {"CallAlreadyEndedError"})) {
        return QCoreApplication::translate("MeetingUI", "The call has already ended.");
    }
    if (detail::containsAnyInsensitive(raw, {"CallPermissionDeniedError"})) {
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this call.");
    }

    if (detail::containsAnyInsensitive(raw, {"RecordNotFoundError", "not found room"})) {
        return QCoreApplication::translate("MeetingUI", "The requested record or meeting was not found on the current server.");
    }
    if ((code == 1001 && raw.isEmpty()) || detail::containsAnyInsensitive(raw, {"ArgsError"})) {
        return QCoreApplication::translate("MeetingUI", "Invalid request parameters.");
    }
    if (detail::containsAnyInsensitive(raw, {"ServerInternalError"})) {
        return QCoreApplication::translate("MeetingUI", "Server internal error. Please try again later.");
    }
    if (detail::containsAnyInsensitive(raw, {"DatabaseError"})) {
        return QCoreApplication::translate("MeetingUI", "Server database error. Please try again later.");
    }
    if (err.failureLayer == HttpFailureLayer::Business && detail::containsAnyInsensitive(raw, {"NetworkError"})) {
        return QCoreApplication::translate("MeetingUI", "Server network error. Please try again later.");
    }
    if (detail::containsAnyInsensitive(raw, {"DataError"})) {
        return QCoreApplication::translate("MeetingUI", "Invalid server data. Please try again later.");
    }
    if (err.failureLayer == HttpFailureLayer::Parse ||
        raw.startsWith(QLatin1String("Failed to parse response JSON:"), Qt::CaseInsensitive)) {
        return QCoreApplication::translate("MeetingUI", "Unable to parse the server response.");
    }

    if (!raw.isEmpty()) {
        return err.message;
    }
    return fallback;
}

} // namespace OpenMeeting
