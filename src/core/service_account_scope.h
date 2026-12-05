// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/account_scope.h"
#include "src/net/credential_store.h"

#include <QtCore/QByteArray>

namespace OpenMeeting {

inline QString localServiceAccountScopeKey(bool loggedIn, const QString &userId, const QString &serviceUrl) {
    const QString accountId = userId.trimmed();
    if (!loggedIn || accountId.isEmpty()) return QStringLiteral("anonymous");

    // Legacy account-only paths have no trustworthy service binding.
    const auto endpoint = canonicalServiceUrl(serviceUrl).toUtf8();
    const auto account = accountId.toUtf8();
    const QString scope = QString::fromStdString(cohavora::account::ServiceAccountScope(
        {endpoint.constData(), static_cast<std::size_t>(endpoint.size())},
        {account.constData(), static_cast<std::size_t>(account.size())}));
    return scope.isEmpty() ? QStringLiteral("anonymous") : scope;
}

} // namespace OpenMeeting
