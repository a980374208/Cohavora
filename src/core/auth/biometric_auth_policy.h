// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

#include "src/core/auth_request_policy.h"

namespace cohavora::auth {

enum class BiometricLoginMode : int32_t {
    PasswordOnly = 0,
    ResumeUnprotected = 1,
    BiometricLocked = 2,
};

enum class BiometricLogoutMode : int32_t {
    DirectRevoke = 0,
    TwoOptionSheet = 1,
};

enum class BiometricLogoutChoice : int32_t {
    LockKeepBiometric = 0,
    WipeAndRevoke = 1,
};

struct BiometricPolicyInput {
    bool has_saved_token = false;
    bool biometric_protected = false;
    bool device_biometric_ready = false;
    bool locked_by_user = false;
    bool exited_from_error = false;
    bool remember_account = false;
    bool enroll_prompt_dismissed = false;
    bool is_guest = false;
    bool is_cold_start = false;
    bool biometric_prompt_active = false;
};

struct BiometricPolicyDecision {
    BiometricLoginMode login_mode = BiometricLoginMode::PasswordOnly;
    BiometricLogoutMode logout_mode = BiometricLogoutMode::DirectRevoke;
    bool should_auto_prompt_biometric = false;
    bool should_invalidate_biometric_binding = false;
    bool should_show_enroll_prompt = false;
    bool show_password_form_and_biometric_card_only = false;
    bool should_hide_unprotected_resume = false;
};

struct BiometricLogoutEffect {
    bool should_revoke_server_token = false;
    bool should_clear_saved_credentials = false;
    bool should_clear_biometric_binding = false;
    bool should_set_locked_by_user = false;
    bool should_stop_event_stream = false;
    bool should_unbind_push_token = false;
};

class BiometricAuthPolicy final {
public:
    static BiometricPolicyDecision Evaluate(const BiometricPolicyInput& input) noexcept;

    static BiometricLogoutEffect OnLogoutChoice(
        bool biometric_protected,
        BiometricLogoutChoice choice) noexcept;

    static BiometricLogoutEffect OnServerRejection(
        CredentialRejectionV2 rejection_v2) noexcept;

    BiometricPolicyDecision evaluate(const BiometricPolicyInput& input) noexcept;
    BiometricLogoutEffect on_logout_choice(
        bool biometric_protected,
        BiometricLogoutChoice choice) const noexcept;
    BiometricLogoutEffect on_server_rejection(
        CredentialRejectionV2 rejection_v2) const noexcept;

    void reset_cold_start_prompt_memory() noexcept {
        cold_start_prompt_consumed_ = false;
    }

    bool cold_start_prompt_consumed() const noexcept {
        return cold_start_prompt_consumed_;
    }

private:
    bool cold_start_prompt_consumed_ = false;
};

} // namespace cohavora::auth
