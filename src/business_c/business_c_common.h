// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "cohavora_business_c.h"

#include "src/core/security/safe_log_redactor.h"

#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cohavora::media {
class LocalMeetingRecorder;
}

namespace cohavora::business_c {

template <typename T>
inline bool HasValidStructSize(const T* ptr) noexcept {
    return ptr != nullptr && ptr->struct_size == sizeof(T);
}

inline bool IsNullOrEmpty(const char* s) noexcept {
    return s == nullptr || s[0] == '\0';
}

inline std::string SafeString(const char* s) {
    return s ? std::string(s) : std::string();
}

inline std::string_view SafeStringView(const char* s) noexcept {
    return s ? std::string_view(s) : std::string_view();
}

inline cohavora_business_status WriteStringBuffer(
    const std::string_view value,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) noexcept {
    const size_t required = value.size() + 1u;
    if (out_len) {
        *out_len = value.size();
    }
    if (!out_buf || out_cap < required) {
        return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
    }
    if (!value.empty()) {
        std::memcpy(out_buf, value.data(), value.size());
    }
    out_buf[value.size()] = '\0';
    return COHAVORA_BIZ_STATUS_OK;
}

inline void CopyStringTruncated(char* dst, size_t dst_cap, std::string_view src) noexcept {
    if (!dst || dst_cap == 0) return;
    const size_t n = src.size() < (dst_cap - 1u) ? src.size() : (dst_cap - 1u);
    if (n > 0) {
        std::memcpy(dst, src.data(), n);
    }
    dst[n] = '\0';
}

inline void WriteSafeErrorSummary(
    char* out_err_buf,
    size_t out_err_cap,
    std::string_view raw_msg,
    std::string_view fallback_msg = "Internal error.") noexcept {
    if (!out_err_buf || out_err_cap == 0) {
        return;
    }
    try {
        const std::string redacted = cohavora::security::RedactLogText(
            raw_msg.empty() ? fallback_msg : raw_msg);
        CopyStringTruncated(
            out_err_buf,
            out_err_cap,
            redacted.empty() ? fallback_msg : std::string_view(redacted));
    } catch (...) {
        CopyStringTruncated(out_err_buf, out_err_cap, fallback_msg);
    }
}

template <typename Fn>
inline cohavora_business_status GuardStatus(
    Fn&& fn,
    char* out_err_buf = nullptr,
    size_t out_err_cap = 0) noexcept {
    try {
        return fn();
    } catch (const std::bad_alloc&) {
        CopyStringTruncated(out_err_buf, out_err_cap, "Out of memory.");
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument& e) {
        WriteSafeErrorSummary(out_err_buf, out_err_cap, e.what(), "Invalid argument.");
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception& e) {
        WriteSafeErrorSummary(out_err_buf, out_err_cap, e.what(), "Internal C++ exception.");
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        CopyStringTruncated(out_err_buf, out_err_cap, "Unknown internal C++ exception.");
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

template <typename R, typename Fn>
inline R GuardValue(
    R fallback,
    Fn&& fn,
    char* out_err_buf = nullptr,
    size_t out_err_cap = 0) noexcept {
    try {
        return fn();
    } catch (const std::bad_alloc&) {
        CopyStringTruncated(out_err_buf, out_err_cap, "Out of memory.");
        return fallback;
    } catch (const std::exception& e) {
        WriteSafeErrorSummary(out_err_buf, out_err_cap, e.what(), "Internal C++ exception.");
        return fallback;
    } catch (...) {
        CopyStringTruncated(out_err_buf, out_err_cap, "Unknown internal C++ exception.");
        return fallback;
    }
}

template <typename Fn>
inline void GuardVoid(Fn&& fn) noexcept {
    try {
        fn();
    } catch (const std::bad_alloc&) {
    } catch (const std::exception&) {
    } catch (...) {
    }
}

std::shared_ptr<cohavora::media::LocalMeetingRecorder> GetRecorderShared(
    const struct cohavora_recorder* recorder) noexcept;

} // namespace cohavora::business_c
