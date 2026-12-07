// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/os_network_hint.h"

#include <QtCore/QObject>
#include <functional>
#include <memory>

namespace MeetingUI::Platform {

#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
// Create and destroy on the Qt owner thread. Failure disables OS hints.
std::unique_ptr<QObject> ObserveDefaultNetworkPath(
    std::function<void(cohavora::network::PathHint)> onHint);
#else
inline std::unique_ptr<QObject> ObserveDefaultNetworkPath(
    std::function<void(cohavora::network::PathHint)>) {
    return nullptr;
}
#endif

} // namespace MeetingUI::Platform
