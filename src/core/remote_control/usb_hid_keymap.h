// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace livekit::remote_control {

struct WinSet1Scan {
    uint8_t scan_code = 0;
    bool extended = false;

    constexpr bool valid() const noexcept { return scan_code != 0; }
};

inline constexpr int32_t kInvalidMacCgKeyCode = -1;

// Returns true iff hid_usage is a supported standard Keyboard/Keypad (Page 0x07) usage.
bool IsValidUsbHidUsage(uint16_t hid_usage) noexcept;

// Zero-allocation static O(1)/bounded lookups between OS scan/virtual keycodes and USB HID Page 0x07.
uint16_t WinSet1ToUsbHid(uint8_t scan_code, bool extended) noexcept;
WinSet1Scan UsbHidToWinSet1(uint16_t hid_usage) noexcept;

uint16_t LinuxEvdevToUsbHid(uint32_t evdev_code) noexcept;
uint32_t UsbHidToLinuxEvdev(uint16_t hid_usage) noexcept;

uint16_t MacCgKeyCodeToUsbHid(uint16_t cg_keycode) noexcept;
int32_t UsbHidToMacCgKeyCode(uint16_t hid_usage) noexcept;

} // namespace livekit::remote_control
