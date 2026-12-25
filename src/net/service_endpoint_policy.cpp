// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/net/service_endpoint_policy.h"

#include <QtCore/QtGlobal>

#include <atomic>

namespace OpenMeeting {

void initializeServiceEndpointPolicy(bool debugHttpEnabled) {
    if (!cohavora::net_protocol::InitializeGlobalTransportMode(debugHttpEnabled)) {
        qFatal("Service endpoint policy cannot change after initialization");
    }
}

void setRuntimeDebugHttpEnabled(bool enabled) {
    cohavora::net_protocol::SetRuntimeDebugHttpEnabled(enabled);
}

bool isRuntimeDebugHttpEnabled() {
    return cohavora::net_protocol::IsRuntimeDebugHttpEnabled();
}

bool isStartupDebugHttpForced() {
    return cohavora::net_protocol::IsStartupDebugHttpForced();
}

bool isDebugHttpTransportEnabled() {
    return cohavora::net_protocol::IsGlobalDebugHttpEnabled();
}

} // namespace OpenMeeting
