// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <QtCore/QCoreApplication>

#include "src/net/credential_store.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QString>
#include <QtCore/QUrl>

#include "src/core/net_protocol/service_endpoint_policy.h"

namespace OpenMeeting {

// Must be initialized once, before SessionManager or the HTTP client is used.
// Before initialization the policy fails closed and rejects HTTP.
void initializeServiceEndpointPolicy(bool debugHttpEnabled);
void setRuntimeDebugHttpEnabled(bool enabled);
bool isRuntimeDebugHttpEnabled();
bool isStartupDebugHttpForced();
bool isDebugHttpTransportEnabled();

enum class ServiceEndpointStatus {
    Unconfigured,
    InvalidUrl,
    HttpsAllowed,
    DebugHttpAllowed,
    InsecureTransportBlocked,
};

struct ServiceEndpointPolicy {
    ServiceEndpointStatus status = ServiceEndpointStatus::Unconfigured;
    QString canonicalUrl;

    bool requestAllowed() const {
        return status == ServiceEndpointStatus::HttpsAllowed ||
               status == ServiceEndpointStatus::DebugHttpAllowed;
    }

    bool persistenceAllowed() const {
        return requestAllowed();
    }

    bool isDebugHttp() const {
        return status == ServiceEndpointStatus::DebugHttpAllowed;
    }
};

inline bool hasSafeServicePath(const QUrl &url) {
    return cohavora::net_protocol::HasSafeServicePath(
        url.path(QUrl::FullyEncoded).toUtf8().toStdString());
}

inline ServiceEndpointPolicy evaluateServiceEndpoint(const QString &input, bool allowInsecureHttp) {
    const auto res = cohavora::net_protocol::EvaluateServiceEndpoint(
        input.toUtf8().toStdString(),
        allowInsecureHttp);
    auto mapStatus = [](cohavora::net_protocol::ServiceEndpointStatus s) {
        switch (s) {
        case cohavora::net_protocol::ServiceEndpointStatus::Unconfigured:
            return ServiceEndpointStatus::Unconfigured;
        case cohavora::net_protocol::ServiceEndpointStatus::InvalidUrl:
            return ServiceEndpointStatus::InvalidUrl;
        case cohavora::net_protocol::ServiceEndpointStatus::HttpsAllowed:
            return ServiceEndpointStatus::HttpsAllowed;
        case cohavora::net_protocol::ServiceEndpointStatus::DebugHttpAllowed:
            return ServiceEndpointStatus::DebugHttpAllowed;
        case cohavora::net_protocol::ServiceEndpointStatus::InsecureTransportBlocked:
        default:
            return ServiceEndpointStatus::InsecureTransportBlocked;
        }
    };
    return {mapStatus(res.status), QString::fromStdString(res.canonical_url)};
}

inline ServiceEndpointPolicy evaluateServiceEndpoint(const QString &input) {
    return evaluateServiceEndpoint(input, isDebugHttpTransportEnabled());
}

inline bool serviceAllowsCredentialPersistence(const QString &input, bool allowInsecureHttp) {
    return evaluateServiceEndpoint(input, allowInsecureHttp).persistenceAllowed();
}

inline bool serviceAllowsCredentialPersistence(const QString &input) {
    return evaluateServiceEndpoint(input).persistenceAllowed();
}

inline QString serviceEndpointErrorMessage(ServiceEndpointStatus status) {
    switch (status) {
    case ServiceEndpointStatus::Unconfigured:
        return QCoreApplication::translate("MeetingUI", "No HTTPS server URL configured.");
    case ServiceEndpointStatus::InvalidUrl:
        return QCoreApplication::translate("MeetingUI", "Invalid server URL.");
    case ServiceEndpointStatus::InsecureTransportBlocked:
        return QCoreApplication::translate("MeetingUI", "The server must use HTTPS. Enable \"Allow insecure HTTP (debug)\" in Server Settings for debugging.");
    default:
        return {};
    }
}

} // namespace OpenMeeting
