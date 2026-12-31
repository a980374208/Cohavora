// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/net_protocol/openmeeting_protocol.h"
#include "src/net/http_types.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QString>

namespace OpenMeeting {
namespace detail {

inline cohavora::net_protocol::HttpFailureLayer toCoreFailureLayer(HttpFailureLayer layer) noexcept {
    switch (layer) {
    case HttpFailureLayer::Policy:
        return cohavora::net_protocol::HttpFailureLayer::Policy;
    case HttpFailureLayer::Http:
        return cohavora::net_protocol::HttpFailureLayer::Http;
    case HttpFailureLayer::Network:
        return cohavora::net_protocol::HttpFailureLayer::Network;
    case HttpFailureLayer::Business:
        return cohavora::net_protocol::HttpFailureLayer::Business;
    case HttpFailureLayer::Parse:
        return cohavora::net_protocol::HttpFailureLayer::Parse;
    case HttpFailureLayer::None:
    default:
        return cohavora::net_protocol::HttpFailureLayer::None;
    }
}

inline QString localizedMessageForErrorKey(cohavora::net_protocol::BusinessErrorKey key) {
    using cohavora::net_protocol::BusinessErrorKey;
    switch (key) {
    case BusinessErrorKey::AlreadyRegistered:
        return QCoreApplication::translate("MeetingUI", "This account is already registered.");
    case BusinessErrorKey::WrongPassword:
        return QCoreApplication::translate("MeetingUI", "Incorrect account or password.");
    case BusinessErrorKey::AccountNotFound:
        return QCoreApplication::translate("MeetingUI", "Account not found.");
    case BusinessErrorKey::SessionReplaced:
        return QCoreApplication::translate("MeetingUI", "Your account signed in on another device. Please sign in again.");
    case BusinessErrorKey::AccountDisabled:
        return QCoreApplication::translate("MeetingUI", "This account has been disabled by an administrator.");
    case BusinessErrorKey::PasswordChanged:
        return QCoreApplication::translate("MeetingUI", "Your password was changed. Please sign in again.");
    case BusinessErrorKey::SessionRevoked:
        return QCoreApplication::translate("MeetingUI", "This device session was revoked. Please sign in again.");
    case BusinessErrorKey::RefreshTokenExpired:
        return QCoreApplication::translate("MeetingUI", "Your long-lived sign-in session has expired. Please sign in again.");
    case BusinessErrorKey::TokenExpired:
        return QCoreApplication::translate("MeetingUI", "Your sign-in session has expired. Please sign in again.");
    case BusinessErrorKey::MeetingUserLimit:
        return QCoreApplication::translate("MeetingUI", "This account is already in a meeting. Leave the other session or use another account.");
    case BusinessErrorKey::MeetingPassword:
        return QCoreApplication::translate("MeetingUI", "Incorrect meeting password.");
    case BusinessErrorKey::MeetingPermissionDenied:
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this meeting.");
    case BusinessErrorKey::MeetingUnavailable:
        return QCoreApplication::translate("MeetingUI", "This meeting has ended or is unavailable on the current server. Verify the meeting ID and server address.");
    case BusinessErrorKey::MeetingAgentAlreadyOnline:
        return QCoreApplication::translate("MeetingUI", "An AI assistant is already active in this meeting.");
    case BusinessErrorKey::MeetingAgentBusy:
        return QCoreApplication::translate("MeetingUI", "The AI assistant is busy. Please try again shortly.");
    case BusinessErrorKey::ContactBlocked:
        return QCoreApplication::translate("MeetingUI", "Unable to reach this user right now.");
    case BusinessErrorKey::ContactRequestNotFound:
        return QCoreApplication::translate("MeetingUI", "Contact request not found.");
    case BusinessErrorKey::ContactRequestAlreadyHandled:
        return QCoreApplication::translate("MeetingUI", "This contact request has already been handled.");
    case BusinessErrorKey::ContactNotFound:
        return QCoreApplication::translate("MeetingUI", "Contact not found.");
    case BusinessErrorKey::DepartmentNotFound:
        return QCoreApplication::translate("MeetingUI", "Department not found.");
    case BusinessErrorKey::CallBusy:
        return QCoreApplication::translate("MeetingUI", "The contact is currently busy or in another meeting.");
    case BusinessErrorKey::CallNotFound:
        return QCoreApplication::translate("MeetingUI", "The call was not found or has expired.");
    case BusinessErrorKey::CallAlreadyEnded:
        return QCoreApplication::translate("MeetingUI", "The call has already ended.");
    case BusinessErrorKey::CallPermissionDenied:
        return QCoreApplication::translate("MeetingUI", "You do not have permission for this call.");
    case BusinessErrorKey::RecordNotFound:
        return QCoreApplication::translate("MeetingUI", "The requested record or meeting was not found on the current server.");
    case BusinessErrorKey::InvalidParams:
        return QCoreApplication::translate("MeetingUI", "Invalid request parameters.");
    case BusinessErrorKey::ServerInternal:
        return QCoreApplication::translate("MeetingUI", "Server internal error. Please try again later.");
    case BusinessErrorKey::ServerDatabase:
        return QCoreApplication::translate("MeetingUI", "Server database error. Please try again later.");
    case BusinessErrorKey::ServerNetwork:
        return QCoreApplication::translate("MeetingUI", "Server network error. Please try again later.");
    case BusinessErrorKey::ServerData:
        return QCoreApplication::translate("MeetingUI", "Invalid server data. Please try again later.");
    case BusinessErrorKey::ParseFailed:
        return QCoreApplication::translate("MeetingUI", "Unable to parse the server response.");
    case BusinessErrorKey::GuildNotFound:
        return QCoreApplication::translate("MeetingUI", "Server not found or no longer exists.");
    case BusinessErrorKey::GuildInviteInvalid:
        return QCoreApplication::translate("MeetingUI", "The invite code is invalid or has expired.");
    case BusinessErrorKey::GuildPermissionDenied:
        return QCoreApplication::translate("MeetingUI", "You do not have permission to perform this action in this server.");
    case BusinessErrorKey::ChannelNotFound:
        return QCoreApplication::translate("MeetingUI", "Channel not found or has been deleted.");
    case BusinessErrorKey::VoiceChannelFull:
        return QCoreApplication::translate("MeetingUI", "This voice channel is full.");
    case BusinessErrorKey::DmBlockedByPrivacy:
        return QCoreApplication::translate("MeetingUI", "This user does not accept direct messages from you.");
    case BusinessErrorKey::GuildOwnerCannotLeave:
        return QCoreApplication::translate("MeetingUI", "The server owner cannot leave the server.");
    case BusinessErrorKey::ChannelPassword:
        return QCoreApplication::translate("MeetingUI", "Incorrect channel password.");
    case BusinessErrorKey::None:
    case BusinessErrorKey::PolicyBlocked:
    case BusinessErrorKey::Unknown:
    default:
        return {};
    }
}

inline QString localizedMessageForBusinessCode(int code) {
    const auto key = cohavora::net_protocol::ClassifyOpenMeetingError(
        cohavora::net_protocol::HttpFailureLayer::Business,
        0,
        code,
        {},
        false);
    return localizedMessageForErrorKey(key);
}

} // namespace detail

/// Translates raw business server error codes and error identifiers for UI display
/// without mutating HttpError::message at the HTTP transport/protocol layer.
inline QString localizedServerErrorMessage(const HttpError &err, const QString &fallback = QString()) {
    const QString raw = err.message.trimmed();
    if (err.failureLayer == HttpFailureLayer::Policy && !raw.isEmpty()) {
        return raw;
    }

    const QByteArray rawUtf8 = raw.toUtf8();
    const auto key = cohavora::net_protocol::ClassifyOpenMeetingError(
        detail::toCoreFailureLayer(err.failureLayer),
        err.code,
        err.businessCode,
        std::string_view(rawUtf8.constData(), static_cast<size_t>(rawUtf8.size())),
        err.isTokenExpired());

    if (const QString translated = detail::localizedMessageForErrorKey(key); !translated.isEmpty()) {
        return translated;
    }

    const int code = err.businessCode != 0 ? err.businessCode : err.code;
    if (code == 1001 && raw.isEmpty()) {
        return QCoreApplication::translate("MeetingUI", "Invalid request parameters.");
    }

    if (!raw.isEmpty()) {
        return err.message;
    }
    return fallback;
}

} // namespace OpenMeeting
