// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <vector>
#include <optional>
#include <functional>
#include <exception>
#include <asio.hpp>

namespace livekit {

enum class RpcErrorCode {
    APPLICATION_ERROR = 1,
    NETWORK_ERROR = 2,
    TIMEOUT = 3,
    UNSUPPORTED_METHOD = 4,
    REJECTED = 5,
    RESPONSE_PAYLOAD_TOO_LARGE = 6,
    REQUEST_PAYLOAD_TOO_LARGE = 7,
    UNSUPPORTED_VERSION = 8,
    CONNECTION_TIMEOUT = 9,
    RECIPIENT_DISCONNECTED = 10,
    RECIPIENT_NOT_FOUND = 11,
    UNSUPPORTED_SERVER = 12
};

class RpcError : public std::exception {
public:
    RpcError(RpcErrorCode code, std::string message, std::string data = {})
        : code_(code), message_(std::move(message)), data_(std::move(data)) {
        full_msg_ = "RpcError [" + std::to_string(static_cast<int>(code_)) + "]: " + message_;
    }

    RpcErrorCode code() const { return code_; }
    const std::string& message() const { return message_; }
    const std::string& data() const { return data_; }
    const char* what() const noexcept override { return full_msg_.c_str(); }

private:
    RpcErrorCode code_;
    std::string message_;
    std::string data_;
    std::string full_msg_;
};

struct RpcInvocationData {
    std::string request_id;
    std::string caller_identity;
    std::string payload;
    double response_timeout_sec = 15.0;
};

using RpcHandler = std::function<asio::awaitable<std::string>(const RpcInvocationData&)>;

enum class RpcPacketType {
    Request,
    Response,
    Ack
};

enum class RpcWireFormat { ProtobufV1, StreamV2 };

struct RpcPacket {
    static constexpr size_t kMaxPayloadBytes = 15360;
    RpcWireFormat wire_format = RpcWireFormat::ProtobufV1;
    uint32_t version = 1;
    bool unsupported_encoding = false;
    static int ToWireError(int code) {
        switch (static_cast<RpcErrorCode>(code)) {
        case RpcErrorCode::APPLICATION_ERROR: return 1500;
        case RpcErrorCode::NETWORK_ERROR: return 1505;
        case RpcErrorCode::TIMEOUT: return 1502;
        case RpcErrorCode::UNSUPPORTED_METHOD: return 1400;
        case RpcErrorCode::RECIPIENT_NOT_FOUND: return 1401;
        case RpcErrorCode::REQUEST_PAYLOAD_TOO_LARGE: return 1402;
        case RpcErrorCode::UNSUPPORTED_SERVER: return 1403;
        case RpcErrorCode::UNSUPPORTED_VERSION: return 1404;
        case RpcErrorCode::RESPONSE_PAYLOAD_TOO_LARGE: return 1504;
        case RpcErrorCode::CONNECTION_TIMEOUT: return 1501;
        case RpcErrorCode::RECIPIENT_DISCONNECTED: return 1503;
        default: return code;
        }
    }
    static int FromWireError(int code) {
        for (int local : {1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12})
            if (ToWireError(local) == code) return local;
        return code;
    }
    RpcPacketType type = RpcPacketType::Request;
    std::string request_id;
    std::string method;
    std::string payload;
    std::string caller_identity;
    std::string destination_identity;
    double timeout_sec = 15.0;

    bool has_error = false;
    int error_code = 0;
    std::string error_message;
    std::string error_data;
};

} // namespace livekit
