// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/remote_control/usb_hid_keymap.h"

#include <array>

namespace livekit::remote_control {
namespace {

struct KeyMapEntry {
    uint16_t hid;
    uint8_t win_scan;
    bool win_ext;
    uint16_t linux_evdev;
    int16_t mac_cg; // -1 when macOS has no canonical physical keycode; note 0x00 is kVK_ANSI_A
};

constexpr int16_t kNoMac = -1;

// USB HID Usage Page 0x07 <-> Windows Set1 <-> Linux evdev (KEY_*) <-> macOS CGKeyCode.
constexpr std::array<KeyMapEntry, 96> kKeyMap{{
    // Letters A..Z (HID 0x04..0x1D)
    {0x04, 0x1E, false, 30, 0x00},  // A
    {0x05, 0x30, false, 48, 0x0B},  // B
    {0x06, 0x2E, false, 46, 0x08},  // C
    {0x07, 0x20, false, 32, 0x02},  // D
    {0x08, 0x12, false, 18, 0x0E},  // E
    {0x09, 0x21, false, 33, 0x03},  // F
    {0x0A, 0x22, false, 34, 0x05},  // G
    {0x0B, 0x23, false, 35, 0x04},  // H
    {0x0C, 0x17, false, 23, 0x22},  // I
    {0x0D, 0x24, false, 36, 0x26},  // J
    {0x0E, 0x25, false, 37, 0x28},  // K
    {0x0F, 0x26, false, 38, 0x25},  // L
    {0x10, 0x32, false, 50, 0x2E},  // M
    {0x11, 0x31, false, 49, 0x2D},  // N
    {0x12, 0x18, false, 24, 0x1F},  // O
    {0x13, 0x19, false, 25, 0x23},  // P
    {0x14, 0x10, false, 16, 0x0C},  // Q
    {0x15, 0x13, false, 19, 0x0F},  // R
    {0x16, 0x1F, false, 31, 0x01},  // S
    {0x17, 0x14, false, 20, 0x11},  // T
    {0x18, 0x16, false, 22, 0x20},  // U
    {0x19, 0x2F, false, 47, 0x09},  // V
    {0x1A, 0x11, false, 17, 0x0D},  // W
    {0x1B, 0x2D, false, 45, 0x07},  // X
    {0x1C, 0x15, false, 21, 0x10},  // Y
    {0x1D, 0x2C, false, 44, 0x06},  // Z

    // Digits 1..9, 0 (HID 0x1E..0x27)
    {0x1E, 0x02, false, 2, 0x12},   // 1
    {0x1F, 0x03, false, 3, 0x13},   // 2
    {0x20, 0x04, false, 4, 0x14},   // 3
    {0x21, 0x05, false, 5, 0x15},   // 4
    {0x22, 0x06, false, 6, 0x17},   // 5
    {0x23, 0x07, false, 7, 0x16},   // 6
    {0x24, 0x08, false, 8, 0x1A},   // 7
    {0x25, 0x09, false, 9, 0x1C},   // 8
    {0x26, 0x0A, false, 10, 0x19},  // 9
    {0x27, 0x0B, false, 11, 0x1D},  // 0

    // Control & editing keys (HID 0x28..0x39)
    {0x28, 0x1C, false, 28, 0x24},  // Enter / Return
    {0x29, 0x01, false, 1, 0x35},   // Escape
    {0x2A, 0x0E, false, 14, 0x33},  // Backspace / Mac Delete
    {0x2B, 0x0F, false, 15, 0x30},  // Tab
    {0x2C, 0x39, false, 57, 0x31},  // Space
    {0x2D, 0x0C, false, 12, 0x1B},  // Minus
    {0x2E, 0x0D, false, 13, 0x18},  // Equal
    {0x2F, 0x1A, false, 26, 0x21},  // LeftBracket
    {0x30, 0x1B, false, 27, 0x1E},  // RightBracket
    {0x31, 0x2B, false, 43, 0x2A},  // Backslash
    {0x33, 0x27, false, 39, 0x29},  // Semicolon
    {0x34, 0x28, false, 40, 0x27},  // Apostrophe
    {0x35, 0x29, false, 41, 0x32},  // Grave
    {0x36, 0x33, false, 51, 0x2B},  // Comma
    {0x37, 0x34, false, 52, 0x2F},  // Period
    {0x38, 0x35, false, 53, 0x2C},  // Slash
    {0x39, 0x3A, false, 58, 0x39},  // CapsLock

    // Function keys F1..F12 (HID 0x3A..0x45)
    {0x3A, 0x3B, false, 59, 0x7A},  // F1
    {0x3B, 0x3C, false, 60, 0x78},  // F2
    {0x3C, 0x3D, false, 61, 0x63},  // F3
    {0x3D, 0x3E, false, 62, 0x76},  // F4
    {0x3E, 0x3F, false, 63, 0x60},  // F5
    {0x3F, 0x40, false, 64, 0x61},  // F6
    {0x40, 0x41, false, 65, 0x62},  // F7
    {0x41, 0x42, false, 66, 0x64},  // F8
    {0x42, 0x43, false, 67, 0x65},  // F9
    {0x43, 0x44, false, 68, 0x6D},  // F10
    {0x44, 0x57, false, 87, 0x67},  // F11
    {0x45, 0x58, false, 88, 0x6F},  // F12

    // Navigation & system keys (HID 0x46..0x53)
    {0x46, 0x37, true, 99, kNoMac}, // PrintScreen
    {0x47, 0x46, false, 70, kNoMac},// ScrollLock
    {0x49, 0x52, true, 110, 0x72},  // Insert / Help
    {0x4A, 0x47, true, 102, 0x73},  // Home
    {0x4B, 0x49, true, 104, 0x74},  // PageUp
    {0x4C, 0x53, true, 111, 0x75},  // DeleteForward
    {0x4D, 0x4F, true, 107, 0x77},  // End
    {0x4E, 0x51, true, 109, 0x79},  // PageDown
    {0x4F, 0x4D, true, 106, 0x7C},  // RightArrow
    {0x50, 0x4B, true, 105, 0x7B},  // LeftArrow
    {0x51, 0x50, true, 108, 0x7D},  // DownArrow
    {0x52, 0x48, true, 103, 0x7E},  // UpArrow
    {0x53, 0x45, false, 69, 0x47},  // NumLock / Clear

    // Keypad (HID 0x54..0x63)
    {0x54, 0x35, true, 98, 0x4B},   // KP /
    {0x55, 0x37, false, 55, 0x43},  // KP *
    {0x56, 0x4A, false, 74, 0x4E},  // KP -
    {0x57, 0x4E, false, 78, 0x45},  // KP +
    {0x58, 0x1C, true, 96, 0x4C},   // KP Enter
    {0x59, 0x4F, false, 79, 0x53},  // KP 1
    {0x5A, 0x50, false, 80, 0x54},  // KP 2
    {0x5B, 0x51, false, 81, 0x55},  // KP 3
    {0x5C, 0x4B, false, 75, 0x56},  // KP 4
    {0x5D, 0x4C, false, 76, 0x57},  // KP 5
    {0x5E, 0x4D, false, 77, 0x58},  // KP 6
    {0x5F, 0x47, false, 71, 0x59},  // KP 7
    {0x60, 0x48, false, 72, 0x5B},  // KP 8
    {0x61, 0x49, false, 73, 0x5C},  // KP 9
    {0x62, 0x52, false, 82, 0x52},  // KP 0
    {0x63, 0x53, false, 83, 0x41},  // KP .

    // ISO & Application (HID 0x64..0x65)
    {0x64, 0x56, false, 86, 0x0A},  // NonUSBackslash / Section
    {0x65, 0x5D, true, 127, 0x6E},  // Application / ContextualMenu
}};

constexpr std::array<KeyMapEntry, 8> kModifierMap{{
    {0xE0, 0x1D, false, 29, 0x3B},  // LeftControl
    {0xE1, 0x2A, false, 42, 0x38},  // LeftShift
    {0xE2, 0x38, false, 56, 0x3A},  // LeftAlt / Option
    {0xE3, 0x5B, true, 125, 0x37},  // LeftGUI / Command
    {0xE4, 0x1D, true, 97, 0x3E},   // RightControl
    {0xE5, 0x36, false, 54, 0x3C},  // RightShift
    {0xE6, 0x38, true, 100, 0x3D},  // RightAlt / Option
    {0xE7, 0x5C, true, 126, 0x36},  // RightGUI / Command
}};

constexpr const KeyMapEntry* FindByHid(uint16_t hid) noexcept {
    if (hid >= 0xE0u && hid <= 0xE7u) {
        return &kModifierMap[hid - 0xE0u];
    }
    for (const auto& entry : kKeyMap) {
        if (entry.hid == hid) return &entry;
    }
    return nullptr;
}

} // namespace

bool IsValidUsbHidUsage(uint16_t hid_usage) noexcept {
    return FindByHid(hid_usage) != nullptr;
}

uint16_t WinSet1ToUsbHid(uint8_t scan_code, bool extended) noexcept {
    if (scan_code == 0) return 0;
    for (const auto& entry : kModifierMap) {
        if (entry.win_scan == scan_code && entry.win_ext == extended) return entry.hid;
    }
    for (const auto& entry : kKeyMap) {
        if (entry.win_scan == scan_code && entry.win_ext == extended) return entry.hid;
    }
    return 0;
}

WinSet1Scan UsbHidToWinSet1(uint16_t hid_usage) noexcept {
    if (const auto* entry = FindByHid(hid_usage)) {
        return WinSet1Scan{entry->win_scan, entry->win_ext};
    }
    return {};
}

uint16_t LinuxEvdevToUsbHid(uint32_t evdev_code) noexcept {
    if (evdev_code == 0) return 0;
    for (const auto& entry : kModifierMap) {
        if (entry.linux_evdev == evdev_code) return entry.hid;
    }
    for (const auto& entry : kKeyMap) {
        if (entry.linux_evdev == evdev_code) return entry.hid;
    }
    return 0;
}

uint32_t UsbHidToLinuxEvdev(uint16_t hid_usage) noexcept {
    if (const auto* entry = FindByHid(hid_usage)) {
        return entry->linux_evdev;
    }
    return 0;
}

uint16_t MacCgKeyCodeToUsbHid(uint16_t cg_keycode) noexcept {
    for (const auto& entry : kModifierMap) {
        if (entry.mac_cg >= 0 && static_cast<uint16_t>(entry.mac_cg) == cg_keycode) {
            return entry.hid;
        }
    }
    for (const auto& entry : kKeyMap) {
        if (entry.mac_cg >= 0 && static_cast<uint16_t>(entry.mac_cg) == cg_keycode) {
            return entry.hid;
        }
    }
    return 0;
}

int32_t UsbHidToMacCgKeyCode(uint16_t hid_usage) noexcept {
    if (const auto* entry = FindByHid(hid_usage)) {
        return entry->mac_cg;
    }
    return kInvalidMacCgKeyCode;
}

} // namespace livekit::remote_control
