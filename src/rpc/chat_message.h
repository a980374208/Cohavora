// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <vector>
#include <optional>
#include <chrono>
#include <nlohmann/json.hpp>

namespace livekit {

struct ChatMessage {
    std::string id;
    int64_t timestamp = 0; // Send timestamp in milliseconds
    std::optional<int64_t> edit_timestamp; // Edit timestamp in milliseconds (if edited)
    std::string message; // Message text
    std::string sender_identity; // Sender Identity
    std::vector<std::string> destination_identities; // Target recipient identities (broadcast to whole room if empty)
    bool is_deleted = false;

    // Serialize to LiveKit lk.chat JSON format
    std::string Encode() const {
        nlohmann::json j;
        j["id"] = id;
        j["timestamp"] = timestamp;
        j["message"] = message;
        if (edit_timestamp.has_value()) {
            j["edit_timestamp"] = edit_timestamp.value();
        }
        if (!destination_identities.empty()) {
            j["destination_identities"] = destination_identities;
        }
        if (is_deleted) {
            j["is_deleted"] = true;
        }
        return j.dump();
    }

    // Deserialize from LiveKit lk.chat JSON format
    static std::optional<ChatMessage> Decode(const std::string& payload, const std::string& sender = "") {
        try {
            auto j = nlohmann::json::parse(payload);
            ChatMessage msg;
            msg.id = j.value("id", "");
            msg.timestamp = j.value("timestamp", static_cast<int64_t>(0));
            msg.message = j.value("message", "");
            msg.sender_identity = sender;
            if (j.contains("edit_timestamp") && !j["edit_timestamp"].is_null()) {
                msg.edit_timestamp = j["edit_timestamp"].get<int64_t>();
            }
            if (j.contains("destination_identities") && j["destination_identities"].is_array()) {
                msg.destination_identities = j["destination_identities"].get<std::vector<std::string>>();
            }
            msg.is_deleted = j.value("is_deleted", false);
            return msg;
        } catch (...) {
            return std::nullopt;
        }
    }
};

} // namespace livekit
