// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/auth/biometric_auth_policy.h"

namespace cohavora::auth {

BiometricPolicyDecision BiometricAuthPolicy::Evaluate(
    const BiometricPolicyInput& input) noexcept {
    BiometricPolicyDecision out{};
    out.logout_mode = (input.biometric_protected && !input.is_guest)
        ? BiometricLogoutMode::TwoOptionSheet
        : BiometricLogoutMode::DirectRevoke;

    out.should_hide_unprotected_resume = input.biometric_protected;

    if (input.biometric_protected && !input.device_biometric_ready) {
        out.should_invalidate_biometric_binding = true;
    }

    if (!input.has_saved_token || input.is_guest) {
        out.login_mode = BiometricLoginMode::PasswordOnly;
    } else if (input.biometric_protected) {
        if (!input.device_biometric_ready) {
            out.login_mode = BiometricLoginMode::PasswordOnly;
        } else {
            out.login_mode = BiometricLoginMode::BiometricLocked;
        }
    } else {
        out.login_mode = BiometricLoginMode::ResumeUnprotected;
    }

    out.show_password_form_and_biometric_card_only =
        (out.login_mode == BiometricLoginMode::BiometricLocked);

    out.should_auto_prompt_biometric =
        (out.login_mode == BiometricLoginMode::BiometricLocked) &&
        input.is_cold_start &&
        !input.locked_by_user &&
        !input.exited_from_error &&
        !input.biometric_prompt_active;

    out.should_show_enroll_prompt =
        !input.is_guest &&
        input.remember_account &&
        input.device_biometric_ready &&
        !input.biometric_protected &&
        !input.enroll_prompt_dismissed;

    return out;
}

BiometricLogoutEffect BiometricAuthPolicy::OnLogoutChoice(
    bool biometric_protected,
    BiometricLogoutChoice choice) noexcept {
    BiometricLogoutEffect out{};
    out.should_stop_event_stream = true;
    out.should_unbind_push_token = true;

    if (biometric_protected && choice == BiometricLogoutChoice::LockKeepBiometric) {
        out.should_revoke_server_token = false;
        out.should_clear_saved_credentials = false;
        out.should_clear_biometric_binding = false;
        out.should_set_locked_by_user = true;
    } else {
        out.should_revoke_server_token = true;
        out.should_clear_saved_credentials = true;
        out.should_clear_biometric_binding = true;
        out.should_set_locked_by_user = false;
    }
    return out;
}

BiometricLogoutEffect BiometricAuthPolicy::OnServerRejection(
    CredentialRejectionV2 rejection_v2) noexcept {
    BiometricLogoutEffect out{};
    if (rejection_v2 == CredentialRejectionV2::None ||
        rejection_v2 == CredentialRejectionV2::TransientBackendUnavailable) {
        return out;
    }
    // 401 / kicked / password-changed / session-revoked / refresh-expired:
    // force full local credential & biometric wipe regardless of biometric setting.
    out.should_revoke_server_token = false;
    out.should_clear_saved_credentials = true;
    out.should_clear_biometric_binding = true;
    out.should_set_locked_by_user = false;
    out.should_stop_event_stream = true;
    out.should_unbind_push_token = true;
    return out;
}

BiometricPolicyDecision BiometricAuthPolicy::evaluate(
    const BiometricPolicyInput& input) noexcept {
    auto decision = Evaluate(input);
    if (decision.should_auto_prompt_biometric) {
        if (cold_start_prompt_consumed_) {
            decision.should_auto_prompt_biometric = false;
        } else {
            cold_start_prompt_consumed_ = true;
        }
    }
    return decision;
}

BiometricLogoutEffect BiometricAuthPolicy::on_logout_choice(
    bool biometric_protected,
    BiometricLogoutChoice choice) const noexcept {
    return OnLogoutChoice(biometric_protected, choice);
}

BiometricLogoutEffect BiometricAuthPolicy::on_server_rejection(
    CredentialRejectionV2 rejection_v2) const noexcept {
    return OnServerRejection(rejection_v2);
}

} // namespace cohavora::auth
