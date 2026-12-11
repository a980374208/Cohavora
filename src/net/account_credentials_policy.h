// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/net_protocol/service_endpoint_policy.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QString>

namespace OpenMeeting {

inline constexpr int kMinAccountLength = 5;
inline constexpr int kMaxAccountLength = 12;
inline constexpr int kMinPasswordLength = 6;
inline constexpr int kMaxPasswordLength = 16;

enum class CredentialValidationError { None, AccountLength, PasswordLength };

enum class PasswordUpdateValidationError {
    None = 0,
    CurrentPasswordRequired = 1,
    NewPasswordLength = 2,
    ConfirmMismatch = 3,
    SameAsCurrent = 4,
};

// Validate without truncating or normalizing credentials, especially passwords.
inline CredentialValidationError validateAccountCredentials(
        const QString &account, const QString &password) {
    if (account.size() < kMinAccountLength || account.size() > kMaxAccountLength) {
        return CredentialValidationError::AccountLength;
    }
    if (password.size() < kMinPasswordLength || password.size() > kMaxPasswordLength) {
        return CredentialValidationError::PasswordLength;
    }
    return CredentialValidationError::None;
}

inline QString credentialValidationMessage(CredentialValidationError error) {
    switch (error) {
    case CredentialValidationError::AccountLength:
        return QCoreApplication::translate("MeetingUI", "The account must contain %1-%2 characters")
            .arg(kMinAccountLength).arg(kMaxAccountLength);
    case CredentialValidationError::PasswordLength:
        return QCoreApplication::translate("MeetingUI", "The password must contain %1-%2 characters")
            .arg(kMinPasswordLength).arg(kMaxPasswordLength);
    case CredentialValidationError::None:
        return {};
    }
    return {};
}

inline PasswordUpdateValidationError validatePasswordUpdate(
        const QString &currentPassword,
        const QString &newPassword,
        const QString &confirmPassword) {
    const QByteArray currUtf8 = currentPassword.toUtf8();
    const QByteArray newUtf8 = newPassword.toUtf8();
    const QByteArray confUtf8 = confirmPassword.toUtf8();
    const auto res = cohavora::net_protocol::ValidatePasswordUpdate(
        std::string_view(currUtf8.constData(), static_cast<size_t>(currUtf8.size())),
        std::string_view(newUtf8.constData(), static_cast<size_t>(newUtf8.size())),
        std::string_view(confUtf8.constData(), static_cast<size_t>(confUtf8.size())));
    switch (res) {
    case cohavora::net_protocol::PasswordUpdateValidationError::None:
        return PasswordUpdateValidationError::None;
    case cohavora::net_protocol::PasswordUpdateValidationError::CurrentPasswordRequired:
        return PasswordUpdateValidationError::CurrentPasswordRequired;
    case cohavora::net_protocol::PasswordUpdateValidationError::NewPasswordLength:
        return PasswordUpdateValidationError::NewPasswordLength;
    case cohavora::net_protocol::PasswordUpdateValidationError::ConfirmMismatch:
        return PasswordUpdateValidationError::ConfirmMismatch;
    case cohavora::net_protocol::PasswordUpdateValidationError::SameAsCurrent:
    default:
        return PasswordUpdateValidationError::SameAsCurrent;
    }
}

inline QString passwordUpdateValidationMessage(PasswordUpdateValidationError error) {
    switch (error) {
    case PasswordUpdateValidationError::CurrentPasswordRequired:
        return QCoreApplication::translate("MeetingUI", "Enter your current password.");
    case PasswordUpdateValidationError::NewPasswordLength:
        return QCoreApplication::translate("MeetingUI", "The password must contain %1-%2 characters")
            .arg(kMinPasswordLength).arg(kMaxPasswordLength);
    case PasswordUpdateValidationError::ConfirmMismatch:
        return QCoreApplication::translate("MeetingUI", "The new passwords do not match.");
    case PasswordUpdateValidationError::SameAsCurrent:
        return QCoreApplication::translate("MeetingUI", "The new password must be different from your current password.");
    case PasswordUpdateValidationError::None:
    default:
        return {};
    }
}

} // namespace OpenMeeting
