// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace cohavora::security {

inline constexpr size_t kMaxRedactorInputBytes = 16 * 1024;
inline constexpr size_t kMaxRedactorOutputBytes = 4 * 1024;

// Redacts query string and fragment components from a raw URL.
std::string RedactUrl(std::string_view raw_url);

// Linear-time (no std::regex) defensive log redactor covering SDP/ICE payloads,
// JWTs, HTTP auth headers, JSON secret keys, key=value secrets, API key tokens,
// and inline URL query strings. Clamps output on valid UTF-8 boundaries.
std::string RedactLogText(std::string_view raw_text);

// Helper: UTF-8 safe truncation to at most max_bytes without splitting a multi-byte sequence.
std::string TruncateUtf8Bytes(std::string_view text, size_t max_bytes);

} // namespace cohavora::security
