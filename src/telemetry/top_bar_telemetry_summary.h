// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/telemetry/session_telemetry.h"

#include <QtCore/QMetaType>
#include <QtCore/QStringView>

#include <cstdint>

namespace OpenMeeting {

inline livekit::telemetry::Availability ParseTelemetryAvailability(QStringView name) noexcept {
    using livekit::telemetry::Availability;
    if (name == u"VALID") return Availability::Valid;
    if (name == u"WARMING_UP") return Availability::WarmingUp;
    if (name == u"NOT_EXPECTED") return Availability::NotExpected;
    if (name == u"UNSUPPORTED") return Availability::Unsupported;
    if (name == u"TIMEOUT") return Availability::Timeout;
    if (name == u"STALE") return Availability::Stale;
    if (name == u"INVALID") return Availability::Invalid;
    return Availability::Unknown;
}

struct TopBarTelemetrySummary {
    uint64_t sessionGeneration = 0;
    uint64_t revision = 0;
    livekit::telemetry::Availability availability = livekit::telemetry::Availability::Unknown;
    double coverage = 0.0;
    int64_t sampleAgeMs = -1;
    bool statsSamplingEnabled = false;
    livekit::telemetry::Availability reconnectVideoAvailability =
        livekit::telemetry::Availability::Unknown;
    uint64_t reconnectVideoRecovered = 0;
    uint64_t reconnectVideoExpected = 0;
    bool hasData = false;

    int activeBars() const noexcept {
        if (!hasData) return 0;
        if (availability == livekit::telemetry::Availability::Valid) {
            return coverage >= 0.66 ? 3 : (coverage >= 0.33 ? 2 : 1);
        }
        return availability == livekit::telemetry::Availability::WarmingUp ? 1 : 0;
    }

    bool sameVisualState(const TopBarTelemetrySummary &other) const noexcept {
        return hasData == other.hasData &&
            availability == other.availability &&
            activeBars() == other.activeBars();
    }

    bool operator==(const TopBarTelemetrySummary &) const = default;
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::TopBarTelemetrySummary)
