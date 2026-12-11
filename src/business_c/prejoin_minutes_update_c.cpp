// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/meeting_minutes_policy.h"
#include "src/core/prejoin_device_check.h"
#include "src/update/ed25519_signature.h"

#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace cohavora::business_c;
} // namespace

int32_t cohavora_prejoin_evaluate_device_check(
    int32_t observed_status,
    int64_t age_ms,
    uint8_t same_device,
    uint8_t available) {
    return GuardValue<int32_t>(COHAVORA_DEVICE_CHECK_UNAVAILABLE, [&]() -> int32_t {
        return static_cast<int32_t>(cohavora::media::EvaluateDeviceCheck(
            static_cast<cohavora::media::DeviceCheckStatus>(observed_status),
            age_ms,
            same_device != 0,
            available != 0));
    });
}

const char* cohavora_prejoin_device_check_status_name(int32_t status) {
    return GuardValue<const char*>("unavailable", [&]() -> const char* {
        return cohavora::media::DeviceCheckStatusName(
            static_cast<cohavora::media::DeviceCheckStatus>(status));
    });
}

cohavora_business_status cohavora_minutes_extract(
    const cohavora_minutes_line* lines,
    size_t line_count,
    size_t max_highlights,
    size_t max_tasks,
    cohavora_minutes_selection_visitor_fn visitor,
    void* user_data) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!visitor || (line_count > 0 && !lines)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<cohavora::minutes::Line> cpp_lines;
        cpp_lines.reserve(line_count);
        for (size_t i = 0; i < line_count; ++i) {
            cpp_lines.push_back(cohavora::minutes::Line{
                SafeString(lines[i].speaker),
                SafeString(lines[i].text),
                lines[i].final_caption != 0,
                lines[i].is_caption != 0,
            });
        }
        const auto selection = cohavora::minutes::Extract(cpp_lines, max_highlights, max_tasks);
        visitor(
            selection.highlights.empty() ? nullptr : selection.highlights.data(),
            selection.highlights.size(),
            selection.decisions.empty() ? nullptr : selection.decisions.data(),
            selection.decisions.size(),
            selection.tasks.empty() ? nullptr : selection.tasks.data(),
            selection.tasks.size(),
            user_data);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_ed25519_verify(
    const uint8_t* payload,
    size_t payload_len,
    const uint8_t* signature,
    size_t signature_len,
    const uint8_t* public_key,
    size_t public_key_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!signature || !public_key || (payload_len > 0 && !payload)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view payload_view = (payload_len > 0)
            ? std::string_view(reinterpret_cast<const char*>(payload), payload_len)
            : std::string_view();
        const std::string_view sig_view(
            reinterpret_cast<const char*>(signature), signature_len);
        const std::string_view pk_view(
            reinterpret_cast<const char*>(public_key), public_key_len);
        return Cohavora::Update::VerifyEd25519(payload_view, sig_view, pk_view)
            ? COHAVORA_BIZ_STATUS_OK
            : COHAVORA_BIZ_STATUS_VERIFY_FAILED;
    });
}
