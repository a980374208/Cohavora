// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "invite_key_confirmation.h"
#include "src/core/sensitive_memory_policy.h"

#include <openssl/crypto.h>
#include <openssl/hmac.h>

#include <string>
#include <stdexcept>

// The packaged WebRTC archive keeps BoringSSL symbols isolated from OpenSSL.
// Use the pinned curve25519.h C ABI without mixing the two OpenSSL headers.
extern "C" {
struct spake2_ctx_st;
enum spake2_role_t { spake2_role_alice, spake2_role_bob };
spake2_ctx_st* cohavora_bssl_SPAKE2_CTX_new(
    spake2_role_t, const uint8_t*, size_t, const uint8_t*, size_t);
void cohavora_bssl_SPAKE2_CTX_free(spake2_ctx_st*);
int cohavora_bssl_SPAKE2_generate_msg(
    spake2_ctx_st*, uint8_t*, size_t*, size_t, const uint8_t*, size_t);
int cohavora_bssl_SPAKE2_process_msg(
    spake2_ctx_st*, uint8_t*, size_t*, size_t, const uint8_t*, size_t);
}

namespace livekit {

std::string InviteKeyConfirmation::Binding(const std::array<std::string_view, 5>& fields) {
    std::string result;
    for (const auto field : fields) {
        result += std::to_string(field.size());
        result += ':';
        result.append(field);
    }
    return result;
}

struct InviteKeyConfirmation::State {
    spake2_ctx_st* context = nullptr;
    ~State() { if (context) cohavora_bssl_SPAKE2_CTX_free(context); }
};

std::unique_ptr<InviteKeyConfirmation> InviteKeyConfirmation::Create(
    bool inviter, std::span<const std::uint8_t> password) {
    if (password.empty()) return {};
    MarkSensitiveMemoryUsed();
    constexpr std::uint8_t alice[] = "Cohavora meeting invite SPAKE2/v1 inviter";
    constexpr std::uint8_t bob[] = "Cohavora meeting invite SPAKE2/v1 recipient";
    auto result = std::unique_ptr<InviteKeyConfirmation>(new InviteKeyConfirmation);
    result->state_ = std::make_unique<State>();
    result->state_->context = cohavora_bssl_SPAKE2_CTX_new(
        inviter ? spake2_role_alice : spake2_role_bob,
        inviter ? alice : bob, inviter ? sizeof(alice) - 1 : sizeof(bob) - 1,
        inviter ? bob : alice, inviter ? sizeof(bob) - 1 : sizeof(alice) - 1);
    std::size_t size = 0;
    if (!result->state_->context || !cohavora_bssl_SPAKE2_generate_msg(
            result->state_->context, result->message_.data(), &size,
            result->message_.size(), password.data(), password.size()) ||
        size != result->message_.size()) return {};
    return result;
}

InviteKeyConfirmation::~InviteKeyConfirmation() {
    OPENSSL_cleanse(derived_.data(), derived_.size());
}

bool InviteKeyConfirmation::Process(const Message& peer) {
    if (!state_) return false;
    const bool ok = cohavora_bssl_SPAKE2_process_msg(
        state_->context, derived_.data(), &derived_size_, derived_.size(),
        peer.data(), peer.size()) == 1;
    state_.reset();
    if (!ok || derived_size_ != derived_.size()) {
        OPENSSL_cleanse(derived_.data(), derived_.size());
        derived_size_ = 0;
        return false;
    }
    return true;
}

InviteKeyConfirmation::Message InviteKeyConfirmation::Proof(
    bool inviter, std::string_view binding) const {
    Message result{};
    if (!derived_size_) return result;
    const std::string data = std::string(inviter ? "Cohavora/v1/inviter:" : "Cohavora/v1/recipient:") +
        std::string(binding);
    unsigned int size = 0;
    if (!HMAC(EVP_sha256(), derived_.data(), static_cast<int>(derived_size_),
              reinterpret_cast<const unsigned char*>(data.data()), data.size(), result.data(), &size) ||
        size != result.size()) throw std::runtime_error("Could not compute key confirmation");
    return result;
}

bool InviteKeyConfirmation::Verify(bool inviter, std::string_view binding, const Message& proof) const {
    if (!derived_size_) return false;
    const auto expected = Proof(inviter, binding);
    return CRYPTO_memcmp(expected.data(), proof.data(), proof.size()) == 0;
}

} // namespace livekit
