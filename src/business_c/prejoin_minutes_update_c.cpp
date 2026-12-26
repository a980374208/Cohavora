// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/meeting_minutes_policy.h"
#include "src/core/prejoin_device_check.h"
#include "src/core/update/hap_package_verifier.h"
#include "src/core/update/update_manifest_core.h"
#include "src/update/ed25519_signature.h"

#include <nlohmann/json.hpp>

#include <cstring>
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

cohavora_business_status cohavora_update_authenticate_envelope(
    const uint8_t* envelope_bytes,
    size_t envelope_len,
    const uint8_t* public_key_32,
    size_t public_key_len,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!envelope_bytes || envelope_len == 0u || !public_key_32 || public_key_len != 32u) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view env_view(
            reinterpret_cast<const char*>(envelope_bytes), envelope_len);
        const std::string_view pk_view(
            reinterpret_cast<const char*>(public_key_32), public_key_len);
        const auto payload = cohavora::update::AuthenticateEnvelopePayload(env_view, pk_view);
        if (!payload) {
            return COHAVORA_BIZ_STATUS_VERIFY_FAILED;
        }
        if (out_len) {
            *out_len = payload->size();
        }
        if (!out_buf || out_cap < payload->size()) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        if (!payload->empty()) {
            std::memcpy(out_buf, payload->data(), payload->size());
        }
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_update_authenticate_ohos_manifest_json(
    const uint8_t* envelope_bytes,
    size_t envelope_len,
    const uint8_t* public_key_32,
    size_t public_key_len,
    const char* expected_bundle_name,
    const char* preferred_abi,
    int64_t current_version_code,
    int64_t now_epoch_sec,
    uint8_t allow_debug_http_urls,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!envelope_bytes || envelope_len == 0u || !public_key_32 || public_key_len != 32u) {
            CopyStringTruncated(out_err_buf, out_err_cap, "Invalid update manifest authentication arguments");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view env_view(
            reinterpret_cast<const char*>(envelope_bytes), envelope_len);
        const std::string_view pk_view(
            reinterpret_cast<const char*>(public_key_32), public_key_len);
        std::string err;
        const auto verified = cohavora::update::AuthenticateAndParseOhosManifest(
            env_view,
            pk_view,
            SafeStringView(expected_bundle_name),
            SafeStringView(preferred_abi),
            current_version_code,
            now_epoch_sec,
            allow_debug_http_urls != 0u,
            &err);
        if (!verified) {
            CopyStringTruncated(
                out_err_buf, out_err_cap,
                err.empty() ? std::string_view("Update manifest verification failed") : std::string_view(err));
            return COHAVORA_BIZ_STATUS_VERIFY_FAILED;
        }
        nlohmann::json result = {
            {"version", verified->version},
            {"versionCode", verified->version_code},
            {"bundleName", verified->bundle_name},
            {"abi", verified->abi},
            {"size", verified->size},
            {"sha256", verified->sha256_hex},
            {"signerSha256", verified->signer_sha256_hex},
            {"notes", verified->notes},
            {"forceUpdate", verified->force_update},
            {"publishedAtSec", verified->published_at_epoch_sec},
            {"expiresAtSec", verified->expires_at_epoch_sec.value_or(0)},
            {"updateAvailable", verified->update_available},
            {"urls", verified->urls},
        };
        const std::string serialized = result.dump();
        return WriteStringBuffer(serialized, out_buf, out_cap, out_len);
    }, out_err_buf, out_err_cap);
}

cohavora_business_status cohavora_update_verify_hap_file_with_signer_json(
    const char* hap_file_path,
    int64_t expected_size,
    const char* expected_sha256_hex,
    const char* expected_signer_sha256_hex,
    const char* expected_bundle_name,
    const char* expected_version_name,
    int64_t expected_version_code,
    int64_t min_installed_version_code,
    const char* expected_abi,
    uint8_t require_signing_block,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (IsNullOrEmpty(hap_file_path) || IsNullOrEmpty(expected_sha256_hex)) {
            CopyStringTruncated(out_err_buf, out_err_cap, "Missing HAP path or expected SHA-256");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        cohavora::update::HapVerifyPolicy policy;
        policy.expected_size = expected_size;
        policy.expected_sha256_hex = SafeString(expected_sha256_hex);
        policy.expected_signer_sha256_hex = SafeString(expected_signer_sha256_hex);
        policy.expected_bundle_name = SafeString(expected_bundle_name);
        policy.expected_version_name = SafeString(expected_version_name);
        policy.expected_version_code = expected_version_code;
        policy.min_installed_version_code = min_installed_version_code;
        policy.expected_abi = SafeString(expected_abi);
        policy.require_signing_block = (require_signing_block != 0u);

        cohavora::update::HapVerifiedMetadata meta;
        std::string err;
        if (!cohavora::update::VerifyHapPackageFile(SafeString(hap_file_path), policy, &meta, &err)) {
            CopyStringTruncated(
                out_err_buf, out_err_cap,
                err.empty() ? std::string_view("HAP verification failed") : std::string_view(err));
            return COHAVORA_BIZ_STATUS_VERIFY_FAILED;
        }
        nlohmann::json result = {
            {"bundleName", meta.bundle_name},
            {"versionCode", meta.version_code},
            {"versionName", meta.version_name},
            {"size", meta.file_size},
            {"sha256", meta.sha256_hex},
            {"hasSigningBlock", meta.has_signing_block},
            {"zipEntryCount", meta.zip_entry_count},
            {"totalUncompressedBytes", meta.total_uncompressed_bytes},
        };
        const std::string serialized = result.dump();
        return WriteStringBuffer(serialized, out_buf, out_cap, out_len);
    }, out_err_buf, out_err_cap);
}

cohavora_business_status cohavora_update_verify_hap_file_json(
    const char* hap_file_path,
    int64_t expected_size,
    const char* expected_sha256_hex,
    const char* expected_bundle_name,
    const char* expected_version_name,
    int64_t expected_version_code,
    int64_t min_installed_version_code,
    const char* expected_abi,
    uint8_t require_signing_block,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap) {
    return cohavora_update_verify_hap_file_with_signer_json(
        hap_file_path,
        expected_size,
        expected_sha256_hex,
        nullptr,
        expected_bundle_name,
        expected_version_name,
        expected_version_code,
        min_installed_version_code,
        expected_abi,
        require_signing_block,
        out_buf,
        out_cap,
        out_len,
        out_err_buf,
        out_err_cap);
}
