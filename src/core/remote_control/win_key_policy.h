// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace livekit::remote_control {

enum class KeyPolicyAction : uint8_t {
    Forward = 0,
    BlockByPolicy = 1,
};

struct FilteredKeyStep {
    uint8_t scan_code = 0;
    bool extended = false;
    bool down = false;
};

struct FilteredKeySequence {
    KeyPolicyAction action = KeyPolicyAction::Forward;
    uint8_t count = 0;
    FilteredKeyStep steps[2]{};
};

/**
 * @brief Windows Set 1 scancode filter for remote-control system shortcut policy.
 *
 * Uses deferred Win-key materialization so:
 * - Safe window-management & accessibility chords (Win+Arrows, Win+Shift+Arrows,
 *   Win+Home, Win+Plus/Minus/Esc) materialize Win and forward cleanly without stuck modifiers;
 * - Single-tap Win (Start menu), privileged Win chords (Win+R/X/E/I/U/V/L/K/P/etc.),
 *   Ctrl+Shift+Esc (Task Manager), and Ctrl+Alt+Del are blocked with BlockByPolicy
 *   without revoking the remote-control lease.
 */
class WinSystemKeyFilter final {
public:
    void reset() noexcept {
        ctrl_left_ = false;
        ctrl_right_ = false;
        alt_left_ = false;
        alt_right_ = false;
        shift_left_ = false;
        shift_right_ = false;
        pending_win_active_ = false;
        pending_win_scan_ = 0;
        pending_win_extended_ = true;
        materialized_left_win_ = false;
        materialized_right_win_ = false;
    }

    [[nodiscard]] FilteredKeySequence filter(uint8_t scan_code, bool extended, bool down) noexcept {
        if (isLeftWin(scan_code)) {
            return handleWinKey(0x5B, extended, down, materialized_left_win_);
        }
        if (isRightWin(scan_code)) {
            return handleWinKey(0x5C, extended, down, materialized_right_win_);
        }

        // Update tracked modifier state.
        if (scan_code == 0x1D) {
            if (extended) ctrl_right_ = down;
            else ctrl_left_ = down;
            return forwardSingle(scan_code, extended, down);
        }
        if (scan_code == 0x38) {
            if (extended) alt_right_ = down;
            else alt_left_ = down;
            return forwardSingle(scan_code, extended, down);
        }
        if (scan_code == 0x2A && !extended) {
            shift_left_ = down;
            return forwardSingle(scan_code, extended, down);
        }
        if (scan_code == 0x36 && !extended) {
            shift_right_ = down;
            return forwardSingle(scan_code, extended, down);
        }

        // Block Ctrl+Shift+Esc and Ctrl+Alt+Del on key-down.
        if (down && ctrlHeld() && shiftHeld() && scan_code == 0x01 && !extended) {
            return block();
        }
        if (down && ctrlHeld() && altHeld() && scan_code == 0x53) {
            return block();
        }

        const bool anyWinHeld = pending_win_active_ || materialized_left_win_ || materialized_right_win_;
        if (anyWinHeld) {
            if (!isAllowedWinChordKey(scan_code, extended)) {
                if (down) {
                    return block();
                }
                // Swallow key-up of a blocked Win chord without injecting stray events.
                return block();
            }
            if (down && pending_win_active_) {
                const uint8_t winScan = pending_win_scan_;
                const bool winExt = pending_win_extended_;
                pending_win_active_ = false;
                if (winScan == 0x5B) materialized_left_win_ = true;
                else materialized_right_win_ = true;

                FilteredKeySequence seq{};
                seq.action = KeyPolicyAction::Forward;
                seq.count = 2;
                seq.steps[0] = FilteredKeyStep{winScan, winExt, true};
                seq.steps[1] = FilteredKeyStep{scan_code, extended, true};
                return seq;
            }
        }

        return forwardSingle(scan_code, extended, down);
    }

private:
    static constexpr bool isLeftWin(uint8_t scan_code) noexcept { return scan_code == 0x5B; }
    static constexpr bool isRightWin(uint8_t scan_code) noexcept { return scan_code == 0x5C; }

    static constexpr bool isAllowedWinChordKey(uint8_t scan_code, bool extended) noexcept {
        if (extended) {
            // Arrow keys (snap / multi-monitor move with Shift) and Home.
            return scan_code == 0x4B || scan_code == 0x4D ||
                   scan_code == 0x48 || scan_code == 0x50 ||
                   scan_code == 0x47;
        }
        // Magnifier zoom in/out/exit (= / +, KP +, -, KP -, Esc).
        return scan_code == 0x0D || scan_code == 0x4E ||
               scan_code == 0x0C || scan_code == 0x4A ||
               scan_code == 0x01;
    }

    static constexpr FilteredKeySequence block() noexcept {
        return FilteredKeySequence{KeyPolicyAction::BlockByPolicy, 0, {}};
    }

    static constexpr FilteredKeySequence forwardSingle(uint8_t scan_code, bool extended, bool down) noexcept {
        FilteredKeySequence seq{};
        seq.action = KeyPolicyAction::Forward;
        seq.count = 1;
        seq.steps[0] = FilteredKeyStep{scan_code, extended, down};
        return seq;
    }

    FilteredKeySequence handleWinKey(uint8_t winScan, bool extended, bool down, bool &materialized) noexcept {
        if (down) {
            if (materialized) {
                return forwardSingle(winScan, extended, true);
            }
            pending_win_active_ = true;
            pending_win_scan_ = winScan;
            pending_win_extended_ = extended;
            return block();
        }
        // Key-up: always release if materialized; if still pending, silently drop so Start menu never opens.
        if (materialized) {
            materialized = false;
            if (pending_win_active_ && pending_win_scan_ == winScan) {
                pending_win_active_ = false;
            }
            return forwardSingle(winScan, extended, false);
        }
        if (pending_win_active_ && pending_win_scan_ == winScan) {
            pending_win_active_ = false;
        }
        return block();
    }

    [[nodiscard]] bool ctrlHeld() const noexcept { return ctrl_left_ || ctrl_right_; }
    [[nodiscard]] bool altHeld() const noexcept { return alt_left_ || alt_right_; }
    [[nodiscard]] bool shiftHeld() const noexcept { return shift_left_ || shift_right_; }

    bool ctrl_left_ = false;
    bool ctrl_right_ = false;
    bool alt_left_ = false;
    bool alt_right_ = false;
    bool shift_left_ = false;
    bool shift_right_ = false;

    bool pending_win_active_ = false;
    uint8_t pending_win_scan_ = 0;
    bool pending_win_extended_ = true;
    bool materialized_left_win_ = false;
    bool materialized_right_win_ = false;
};

} // namespace livekit::remote_control
