// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QVariant>
#include <cmath>

namespace OpenMeeting {

// The clipboard, JSON snapshot and assistant share a positive schema. Never
// accept strings (even numeric strings), IDs, endpoints or arbitrary maps.
inline QJsonObject SafeTelemetrySummary(const QVariantMap &snapshot) {
    QJsonObject result;
    const auto enabled = snapshot.value(QStringLiteral("statsSamplingEnabled"));
    const bool sampled = enabled.type() == QVariant::Bool && enabled.toBool();
    if (enabled.type() == QVariant::Bool)
        result.insert(QStringLiteral("statsSamplingEnabled"), sampled);
    const auto metric = [&](const char *key, const char *status = nullptr) {
        if (status && snapshot.value(QString::fromLatin1(status)).toString() != QStringLiteral("VALID"))
            return;
        const auto name = QString::fromLatin1(key);
        const auto value = snapshot.value(name);
        switch (value.type()) {
        case QVariant::Int: case QVariant::UInt: case QVariant::LongLong:
        case QVariant::ULongLong: case QVariant::Double: break;
        default: return;
        }
        const double number = value.toDouble();
        if (std::isfinite(number) && number >= 0 && number <= 9007199254740991.0)
            result.insert(name, number);
    };
    metric("sessionDurationMs", "sessionDurationAvailability");
    metric("admissionToUsableMs", "admissionToUsableAvailability");
    metric("processCpuPercent", "cpuAvailability");
    metric("privateBytes", "memoryAvailability");
    metric("reconnectEpisodes");
    metric("renderBackendFallbacks");
    metric("renderStallCount", "renderStallAvailability");
    metric("cpuHotThreadMsPerS", "cpuRoleAvailability");
    metric("codecEncodeFrameP95Us", "codecTimingAvailability");
    metric("codecDecodeFrameP95Us", "codecTimingAvailability");
    if (sampled && snapshot.value(QStringLiteral("availability")).toString() == QStringLiteral("VALID")) {
        metric("coverage");
        metric("inboundRtpBitrateBps", "inboundRtpTrafficAvailability");
        metric("outboundRtpBitrateBps", "outboundRtpTrafficAvailability");
        metric("inboundPacketLossRatio", "inboundPacketLossAvailability");
        metric("inboundJitterMaxMs", "inboundJitterAvailability");
        metric("mediaPathRttMaxMs", "mediaPathRttAvailability");
        metric("mediaPathSwitches", "mediaPathAvailability");
        metric("audioConcealedRatio", "audioConcealmentAvailability");
        metric("windowInboundNackCount", "inboundFeedbackAvailability");
        metric("windowInboundPliCount", "inboundFeedbackAvailability");
        metric("windowInboundFirCount", "inboundFeedbackAvailability");
    }
    return result;
}

} // namespace OpenMeeting
