// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <openssl/err.h>
#include <openssl/evp.h>
#include <memory>
#include <string_view>

namespace Cohavora::Update {

inline bool VerifyEd25519(std::string_view payload, std::string_view signature,
                          std::string_view publicKey) {
    if (signature.size() != 64 || publicKey.size() != 32) return false;
    using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using Context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    const Key key(EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr,
        reinterpret_cast<const unsigned char*>(publicKey.data()), publicKey.size()), &EVP_PKEY_free);
    const Context context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    static constexpr unsigned char kEmptyPayload = 0;
    const unsigned char* payloadData = payload.empty()
        ? &kEmptyPayload
        : reinterpret_cast<const unsigned char*>(payload.data());
    const bool verified = key && context &&
        EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) == 1 &&
        EVP_DigestVerify(context.get(), reinterpret_cast<const unsigned char*>(signature.data()),
            signature.size(), payloadData, payload.size()) == 1;
    if (!verified) {
        ERR_clear_error();
    }
    return verified;
}

} // namespace Cohavora::Update
