// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/auth_request_policy.h"

#include <QtCore/QString>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonDocument>
#include <QtCore/QList>
#include <functional>
#include <optional>
#include <string>

namespace OpenMeeting {

enum class ErrorCode {
    Success = 0,
    NetworkError = -1,
    ParseError = -2,
    InvalidServiceUrl = -3,
    InsecureTransport = -4,
    RedirectRejected = -5,
    InvalidCredentials = -6,
    RequestSuperseded = -7,
    // OpenMeeting uses openimsdk/tools/errs for token validation errors.
    // Its application codes 100002/100010 mean password error/session replaced.
    TokenExpired = 1501,
    TokenInvalid = 1502,
    TokenMalformed = 1503,
    TokenNotValidYet = 1504,
    TokenUnknown = 1505,
    TokenKicked = 1506,
    TokenNotExist = 1507,
    TokenNotFound = 100004,
    SessionReplaced = 100010,
    UnknownError = -999
};

enum class HttpFailureLayer { None, Policy, Http, Network, Business, Parse };

struct HttpRequestContext {
    QString anonymousSessionId;
    QString parentOperationId;
    std::optional<bool> creationEncryption;
};

struct HttpError {
    int code = 0;
    QString message;
    QString operationId;
    QString requestId;
    QString parentOperationId;
    QString anonymousSessionId;
    int httpStatus = 0;
    int networkError = 0;
    int businessCode = 0;
    HttpFailureLayer failureLayer = HttpFailureLayer::None;

    bool isTokenExpired() const {
        return cohavora::auth::ClassifyCredentialRejection(code) !=
            cohavora::auth::CredentialRejection::None;
    }
};

struct ActiveSessionInfo {
    QString sessionId;
    QString deviceId;
    QString deviceName;
    QString appVersion;
    QString platform;
    QString platformGroup;
    qint64 createdAtMs = 0;
    qint64 lastActiveAtMs = 0;
    bool isCurrent = false;
    bool online = true;

    static ActiveSessionInfo fromJson(const QJsonObject &obj) {
        ActiveSessionInfo info;
        info.sessionId = obj.value(QStringLiteral("sessionID")).toString();
        info.deviceId = obj.value(QStringLiteral("deviceID")).toString();
        info.deviceName = obj.value(QStringLiteral("deviceName")).toString();
        info.appVersion = obj.value(QStringLiteral("appVersion")).toString();
        info.platform = obj.value(QStringLiteral("platform")).toString();
        info.platformGroup = obj.value(QStringLiteral("platformGroup")).toString();
        info.createdAtMs = static_cast<qint64>(obj.value(QStringLiteral("createdAtMs")).toDouble(0));
        info.lastActiveAtMs = static_cast<qint64>(obj.value(QStringLiteral("lastActiveAtMs")).toDouble(0));
        info.isCurrent = obj.value(QStringLiteral("isCurrent")).toBool(false);
        const QJsonValue onlineVal = obj.value(QStringLiteral("online"));
        info.online = (onlineVal.isUndefined() || onlineVal.isNull()) ? true : onlineVal.toBool(true);
        return info;
    }

    bool operator==(const ActiveSessionInfo &other) const {
        return sessionId == other.sessionId && deviceId == other.deviceId &&
               deviceName == other.deviceName && appVersion == other.appVersion &&
               platform == other.platform && platformGroup == other.platformGroup &&
               createdAtMs == other.createdAtMs && lastActiveAtMs == other.lastActiveAtMs &&
               isCurrent == other.isCurrent && online == other.online;
    }
};

struct RefreshTokenResult {
    QString accessToken;
    QString refreshToken;
    QString sessionId;
    qint64 tokenVersion = 0;
    qint64 accessTokenExpiresAtMs = 0;
    qint64 refreshTokenExpiresAtMs = 0;
    qint64 serverTimeMs = 0;

    static RefreshTokenResult fromJson(const QJsonObject &obj) {
        RefreshTokenResult res;
        res.accessToken = obj.value(QStringLiteral("accessToken")).toString();
        if (res.accessToken.isEmpty()) {
            res.accessToken = obj.value(QStringLiteral("token")).toString();
        }
        res.refreshToken = obj.value(QStringLiteral("refreshToken")).toString();
        res.sessionId = obj.value(QStringLiteral("sessionID")).toString();
        res.tokenVersion = static_cast<qint64>(obj.value(QStringLiteral("tokenVersion")).toDouble(0));
        res.accessTokenExpiresAtMs = static_cast<qint64>(obj.value(QStringLiteral("accessTokenExpiresAtMs")).toDouble(0));
        res.refreshTokenExpiresAtMs = static_cast<qint64>(obj.value(QStringLiteral("refreshTokenExpiresAtMs")).toDouble(0));
        res.serverTimeMs = static_cast<qint64>(obj.value(QStringLiteral("serverTimeMs")).toDouble(0));
        return res;
    }
};

struct UserInfo {
    QString token;
    QString userId;
    QString nickname;
    QString faceURL;
    QString refreshToken;
    QString sessionId;
    qint64 tokenVersion = 0;
    qint64 accessTokenExpiresAtMs = 0;
    qint64 refreshTokenExpiresAtMs = 0;
    qint64 serverTimeMs = 0;
    QList<ActiveSessionInfo> activeSessions;

    static UserInfo fromJson(const QJsonObject &obj) {
        UserInfo info;
        info.token = obj.value(QStringLiteral("accessToken")).toString();
        if (info.token.isEmpty()) {
            info.token = obj.value(QStringLiteral("token")).toString();
        }
        info.refreshToken = obj.value(QStringLiteral("refreshToken")).toString();
        info.sessionId = obj.value(QStringLiteral("sessionID")).toString();
        info.userId = obj.value(QStringLiteral("userID")).toString();
        info.nickname = obj.value(QStringLiteral("nickname")).toString();
        info.faceURL = obj.value(QStringLiteral("faceURL")).toString();
        info.tokenVersion = static_cast<qint64>(obj.value(QStringLiteral("tokenVersion")).toDouble(0));
        info.accessTokenExpiresAtMs = static_cast<qint64>(obj.value(QStringLiteral("accessTokenExpiresAtMs")).toDouble(0));
        info.refreshTokenExpiresAtMs = static_cast<qint64>(obj.value(QStringLiteral("refreshTokenExpiresAtMs")).toDouble(0));
        info.serverTimeMs = static_cast<qint64>(obj.value(QStringLiteral("serverTimeMs")).toDouble(0));
        const auto sessArr = obj.value(QStringLiteral("activeSessions")).toArray();
        for (const auto &item : sessArr) {
            if (item.isObject()) {
                info.activeSessions.append(ActiveSessionInfo::fromJson(item.toObject()));
            }
        }
        return info;
    }

    QJsonObject toJson() const {
        QJsonObject obj;
        obj[QStringLiteral("token")] = token;
        obj[QStringLiteral("userID")] = userId;
        obj[QStringLiteral("nickname")] = nickname;
        obj[QStringLiteral("faceURL")] = faceURL;
        if (!sessionId.isEmpty()) obj[QStringLiteral("sessionID")] = sessionId;
        if (tokenVersion > 0) obj[QStringLiteral("tokenVersion")] = static_cast<double>(tokenVersion);
        if (accessTokenExpiresAtMs > 0) {
            obj[QStringLiteral("accessTokenExpiresAtMs")] = static_cast<double>(accessTokenExpiresAtMs);
        }
        return obj;
    }
};

struct LiveKitAuthInfo {
    QString url;
    QString token;
    QString meetingId;
    std::optional<bool> e2eeRequired;
};

// Generic asynchronous callback template
template <typename T>
using ResultCallback = std::function<void(bool success, const T &result, const HttpError &error)>;

} // namespace OpenMeeting
