// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "cohavora_business_c.h"

#include <cstring>
#include <memory>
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

std::shared_ptr<cohavora::media::LocalMeetingRecorder> GetRecorderShared(
    const struct cohavora_recorder* recorder) noexcept;

} // namespace cohavora::business_c
