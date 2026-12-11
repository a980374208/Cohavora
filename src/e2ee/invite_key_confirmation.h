// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace livekit {

class InviteKeyConfirmation final {
public:
    static constexpr std::size_t kMessageSize = 32;
    using Message = std::array<std::uint8_t, kMessageSize>;
    static std::string Binding(const std::array<std::string_view, 5>& fields);

    static std::unique_ptr<InviteKeyConfirmation> Create(
        bool inviter, std::span<const std::uint8_t> password);
    ~InviteKeyConfirmation();
    InviteKeyConfirmation(const InviteKeyConfirmation&) = delete;
    InviteKeyConfirmation& operator=(const InviteKeyConfirmation&) = delete;

    const Message& message() const noexcept { return message_; }
    bool Process(const Message& peer);
    Message Proof(bool inviter, std::string_view binding) const;
    bool Verify(bool inviter, std::string_view binding, const Message& proof) const;

private:
    InviteKeyConfirmation() = default;
    struct State;
    std::unique_ptr<State> state_;
    Message message_{};
    std::array<std::uint8_t, 64> derived_{};
    std::size_t derived_size_ = 0;
};

} // namespace livekit
