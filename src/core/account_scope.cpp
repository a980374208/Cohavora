// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "account_scope.h"

#include <algorithm>
#include <array>
#include <span>
#include <openssl/sha.h>

namespace cohavora::account {

std::string ServiceAccountScope(std::string_view endpoint, std::string_view account) {
    const auto schemeEnd = endpoint.find("://");
    if (account.empty() || account.find('\0') != std::string_view::npos ||
        endpoint.find('\0') != std::string_view::npos ||
        endpoint.find_first_of("?#\\") != std::string_view::npos) return {};

    // Preserve desktop's historical empty-endpoint bucket for local archives.
    std::string identity;
    if (!endpoint.empty()) {
        if (schemeEnd == std::string_view::npos) return {};
        const auto authorityEnd = endpoint.find('/', schemeEnd + 3);
        identity = endpoint.substr(0, authorityEnd);
        std::transform(identity.begin(), identity.end(), identity.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        });
        const auto scheme = std::string_view(identity).substr(0, schemeEnd);
        const auto authority = std::string_view(identity).substr(schemeEnd + 3);
        if ((scheme != "https" && scheme != "http") || authority.empty() ||
            authority.find('@') != std::string_view::npos) return {};
        const std::string_view defaultPort = scheme == "https" ? ":443" : ":80";
        if (identity.ends_with(defaultPort)) identity.resize(identity.size() - defaultPort.size());
        const auto normalizedAuthority = std::string_view(identity).substr(schemeEnd + 3);
        if (normalizedAuthority.empty() || normalizedAuthority.front() == ':') return {};
        if (normalizedAuthority.front() == '[') {
            const auto closeBracket = normalizedAuthority.find(']');
            if (closeBracket == std::string_view::npos || closeBracket <= 1) return {};
        }
        if (authorityEnd != std::string_view::npos) {
            auto path = endpoint.substr(authorityEnd);
            if (path.ends_with("//")) return {};
            if (path.ends_with('/')) path.remove_suffix(1);
            identity.append(path);
        }
    }
    identity.push_back('\0');
    identity.append(account);

    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    if (!SHA256(reinterpret_cast<const unsigned char*>(identity.data()), identity.size(), digest.data())) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string key = "acct_v2_";
    for (const auto byte : std::span(digest).first<16>()) {
        key.push_back(hex[byte >> 4]);
        key.push_back(hex[byte & 15]);
    }
    return key;
}

}
