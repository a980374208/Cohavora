// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/core/remote_control/remote_control.h"

namespace MeetingUI {
// Physical keys only. v2 carries a Windows Set1 make code and an E0 flag;
// layouts, IME/text and E1 sequences are outside this protocol.
std::optional<livekit::remote_control::Input> RemoteControlKey(
    livekit::remote_control::NativeKeyEncoding,
    uint32_t nativeScanCode,
    uint32_t nativeVirtualKey,
    bool down);

inline std::optional<livekit::remote_control::Input> RemoteControlKey(
    livekit::remote_control::NativeKeyEncoding encoding,
    uint32_t nativeScanCode,
    bool down) {
    return RemoteControlKey(encoding, nativeScanCode, 0, down);
}
}
