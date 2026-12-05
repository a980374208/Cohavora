// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/account_scope.h"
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
    try {
        const auto scope = cohavora::account::ServiceAccountScope(
            SafeStringView(endpoint), SafeStringView(account));
        return WriteStringBuffer(scope, out_buf, out_cap, out_len);
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

int32_t cohavora_account_evaluate_saved_session(
    uint8_t binding_matches,
    uint8_t has_token,
    uint8_t automatic,
    uint8_t auto_login_allowed) {
    return static_cast<int32_t>(cohavora::account::EvaluateSavedSession(
        binding_matches != 0,
        has_token != 0,
        automatic != 0,
        auto_login_allowed != 0));
}

int32_t cohavora_auth_classify_credential_rejection(int32_t business_code) {
    return static_cast<int32_t>(
        cohavora::auth::ClassifyCredentialRejection(business_code));
}

uint8_t cohavora_auth_can_retry_without_response(const char* path) {
    if (!path) return 0;
    return cohavora::auth::CanRetryWithoutResponse(SafeStringView(path)) ? 1 : 0;
}

int64_t cohavora_events_retry_delay_ms(
    int64_t initial_ms,
    int64_t maximum_ms,
    int32_t attempt,
    int32_t jitter_permille) {
    return cohavora::events::RetryDelayMs(
        initial_ms, maximum_ms, attempt, jitter_permille);
}
