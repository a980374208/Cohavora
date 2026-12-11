// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/account_scope.h"
#include "src/core/auth/biometric_auth_policy.h"
#include "src/core/auth_request_policy.h"
#include "src/core/user_event_retry_policy.h"

namespace {
using namespace cohavora::business_c;
} // namespace

cohavora_business_status cohavora_account_service_scope(
    const char* endpoint,
    const char* account,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto scope = cohavora::account::ServiceAccountScope(
            SafeStringView(endpoint), SafeStringView(account));
        return WriteStringBuffer(scope, out_buf, out_cap, out_len);
    });
}

int32_t cohavora_account_evaluate_saved_session(
    uint8_t binding_matches,
    uint8_t has_token,
    uint8_t automatic,
    uint8_t auto_login_allowed) {
    return GuardValue<int32_t>(COHAVORA_SAVED_SESSION_INVALID, [&]() -> int32_t {
        return static_cast<int32_t>(cohavora::account::EvaluateSavedSession(
            binding_matches != 0,
            has_token != 0,
            automatic != 0,
            auto_login_allowed != 0));
    });
}

int32_t cohavora_auth_classify_credential_rejection(int32_t business_code) {
    return GuardValue<int32_t>(COHAVORA_CRED_REJECTION_NONE, [&]() -> int32_t {
        return static_cast<int32_t>(
            cohavora::auth::ClassifyCredentialRejection(business_code));
    });
}

uint8_t cohavora_auth_can_retry_without_response(const char* path) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!path) return 0u;
        return cohavora::auth::CanRetryWithoutResponse(SafeStringView(path)) ? 1u : 0u;
    });
}

int32_t cohavora_auth_classify_rejection_v2(
    int32_t http_status,
    int32_t business_code,
    const char* ws_or_header_reason) {
    return GuardValue<int32_t>(COHAVORA_CRED_V2_NONE, [&]() -> int32_t {
        return static_cast<int32_t>(
            cohavora::auth::ClassifyCredentialRejectionV2(
                http_status, business_code, SafeStringView(ws_or_header_reason)));
    });
}

uint8_t cohavora_auth_can_replay_after_refresh(const char* path) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!path) return 0u;
        return cohavora::auth::CanReplayAfterTokenRefresh(SafeStringView(path)) ? 1u : 0u;
    });
}

int64_t cohavora_auth_next_proactive_refresh_delay_ms(
    int64_t client_now_ms,
    int64_t server_clock_offset_ms,
    int64_t access_issued_at_ms,
    int64_t access_expires_at_ms,
    int32_t jitter_permille) {
    return GuardValue<int64_t>(60000, [&]() -> int64_t {
        return cohavora::auth::NextProactiveRefreshDelayMs(
            client_now_ms, server_clock_offset_ms, access_issued_at_ms, access_expires_at_ms, jitter_permille);
    });
}

int32_t cohavora_auth_decide_recovery_action(
    int32_t rejection_v2,
    uint8_t refresh_transport_failed,
    uint8_t has_refresh_token) {
    return GuardValue<int32_t>(COHAVORA_RECOVERY_KEEP_SESSION_BACKOFF, [&]() -> int32_t {
        int32_t clamped = rejection_v2;
        if (clamped < COHAVORA_CRED_V2_NONE ||
            clamped > COHAVORA_CRED_V2_TRANSIENT_BACKEND_UNAVAILABLE) {
            clamped = COHAVORA_CRED_V2_NONE;
        }
        return static_cast<int32_t>(
            cohavora::auth::DecideSessionRecoveryAction(
                static_cast<cohavora::auth::CredentialRejectionV2>(clamped),
                refresh_transport_failed != 0,
                has_refresh_token != 0));
    });
}

int64_t cohavora_events_retry_delay_ms(
    int64_t initial_ms,
    int64_t maximum_ms,
    int32_t attempt,
    int32_t jitter_permille) {
    return GuardValue<int64_t>(initial_ms > 0 ? initial_ms : 1000, [&]() -> int64_t {
        return cohavora::events::RetryDelayMs(
            initial_ms, maximum_ms, attempt, jitter_permille);
    });
}

cohavora_business_status cohavora_biometric_policy_evaluate(
    const cohavora_biometric_policy_input* input,
    cohavora_biometric_policy_decision* out_decision) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(input) || !HasValidStructSize(out_decision)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        cohavora::auth::BiometricPolicyInput cpp_in{};
        cpp_in.has_saved_token = (input->has_saved_token != 0);
        cpp_in.biometric_protected = (input->biometric_protected != 0);
        cpp_in.device_biometric_ready = (input->device_biometric_ready != 0);
        cpp_in.locked_by_user = (input->locked_by_user != 0);
        cpp_in.exited_from_error = (input->exited_from_error != 0);
        cpp_in.remember_account = (input->remember_account != 0);
        cpp_in.enroll_prompt_dismissed = (input->enroll_prompt_dismissed != 0);
        cpp_in.is_guest = (input->is_guest != 0);
        cpp_in.is_cold_start = (input->is_cold_start != 0);
        cpp_in.biometric_prompt_active = (input->biometric_prompt_active != 0);

        const auto decision = cohavora::auth::BiometricAuthPolicy::Evaluate(cpp_in);
        std::memset(out_decision, 0, sizeof(*out_decision));
        out_decision->struct_size = sizeof(*out_decision);
        out_decision->login_mode = static_cast<int32_t>(decision.login_mode);
        out_decision->logout_mode = static_cast<int32_t>(decision.logout_mode);
        out_decision->should_auto_prompt_biometric =
            decision.should_auto_prompt_biometric ? 1u : 0u;
        out_decision->should_invalidate_biometric_binding =
            decision.should_invalidate_biometric_binding ? 1u : 0u;
        out_decision->should_show_enroll_prompt =
            decision.should_show_enroll_prompt ? 1u : 0u;
        out_decision->show_password_form_and_biometric_card_only =
            decision.show_password_form_and_biometric_card_only ? 1u : 0u;
        out_decision->should_hide_unprotected_resume =
            decision.should_hide_unprotected_resume ? 1u : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_biometric_policy_on_logout_choice(
    uint8_t biometric_protected,
    int32_t choice,
    cohavora_biometric_logout_effect* out_effect) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(out_effect)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_choice =
            (choice == COHAVORA_BIO_CHOICE_LOCK_KEEP_BIOMETRIC)
                ? cohavora::auth::BiometricLogoutChoice::LockKeepBiometric
                : cohavora::auth::BiometricLogoutChoice::WipeAndRevoke;
        const auto eff = cohavora::auth::BiometricAuthPolicy::OnLogoutChoice(
            biometric_protected != 0, parsed_choice);
        std::memset(out_effect, 0, sizeof(*out_effect));
        out_effect->struct_size = sizeof(*out_effect);
        out_effect->should_revoke_server_token = eff.should_revoke_server_token ? 1u : 0u;
        out_effect->should_clear_saved_credentials = eff.should_clear_saved_credentials ? 1u : 0u;
        out_effect->should_clear_biometric_binding = eff.should_clear_biometric_binding ? 1u : 0u;
        out_effect->should_set_locked_by_user = eff.should_set_locked_by_user ? 1u : 0u;
        out_effect->should_stop_event_stream = eff.should_stop_event_stream ? 1u : 0u;
        out_effect->should_unbind_push_token = eff.should_unbind_push_token ? 1u : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_biometric_policy_on_server_rejection(
    int32_t rejection_v2,
    cohavora_biometric_logout_effect* out_effect) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(out_effect)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        int32_t clamped = rejection_v2;
        if (clamped < COHAVORA_CRED_V2_NONE ||
            clamped > COHAVORA_CRED_V2_TRANSIENT_BACKEND_UNAVAILABLE) {
            clamped = COHAVORA_CRED_V2_NONE;
        }
        const auto eff = cohavora::auth::BiometricAuthPolicy::OnServerRejection(
            static_cast<cohavora::auth::CredentialRejectionV2>(clamped));
        std::memset(out_effect, 0, sizeof(*out_effect));
        out_effect->struct_size = sizeof(*out_effect);
        out_effect->should_revoke_server_token = eff.should_revoke_server_token ? 1u : 0u;
        out_effect->should_clear_saved_credentials = eff.should_clear_saved_credentials ? 1u : 0u;
        out_effect->should_clear_biometric_binding = eff.should_clear_biometric_binding ? 1u : 0u;
        out_effect->should_set_locked_by_user = eff.should_set_locked_by_user ? 1u : 0u;
        out_effect->should_stop_event_stream = eff.should_stop_event_stream ? 1u : 0u;
        out_effect->should_unbind_push_token = eff.should_unbind_push_token ? 1u : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    });
}
