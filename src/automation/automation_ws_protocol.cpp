// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/automation/automation_ws_protocol.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace cohavora::automation {
namespace {

constexpr std::string_view kWebSocketGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

std::string TrimAscii(std::string_view value) {
    std::size_t start = 0;
    while (start < value.size() &&
           (value[start] == ' ' || value[start] == '\t' || value[start] == '\r' || value[start] == '\n')) {
        ++start;
    }
    std::size_t end = value.size();
    while (end > start &&
           (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\r' || value[end - 1] == '\n')) {
        --end;
    }
    return std::string(value.substr(start, end - start));
}

std::string LowerAscii(std::string_view value) {
    std::string out(value);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

bool ContainsCommaSeparatedToken(std::string_view header_value, std::string_view token_lower) {
    std::size_t pos = 0;
    while (pos <= header_value.size()) {
        const std::size_t comma = header_value.find(',', pos);
        const std::string_view part = (comma == std::string_view::npos)
            ? header_value.substr(pos)
            : header_value.substr(pos, comma - pos);
        if (LowerAscii(TrimAscii(part)) == token_lower) {
            return true;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        pos = comma + 1;
    }
    return false;
}

bool ComputeDigest(const EVP_MD* md, std::string_view input, std::vector<std::uint8_t>& out) {
    const int expected_len = EVP_MD_size(md);
    if (expected_len <= 0) {
        return false;
    }
    out.resize(static_cast<std::size_t>(expected_len));
    unsigned int out_len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) {
        out.clear();
        return false;
    }
    const bool ok =
        EVP_DigestInit_ex(ctx, md, nullptr) == 1 &&
        EVP_DigestUpdate(ctx, input.data(), input.size()) == 1 &&
        EVP_DigestFinal_ex(ctx, out.data(), &out_len) == 1;
    EVP_MD_CTX_free(ctx);
    if (!ok) {
        out.clear();
        return false;
    }
    out.resize(out_len);
    return true;
}

} // namespace

std::string Base64Encode(const std::uint8_t* data, std::size_t len) {
    if (data == nullptr || len == 0) {
        return {};
    }
    const std::size_t encoded_cap = 4 * ((len + 2) / 3);
    std::string out(encoded_cap, '\0');
    const int written = EVP_EncodeBlock(
        reinterpret_cast<unsigned char*>(out.data()),
        data,
        static_cast<int>(len));
    if (written <= 0) {
        return {};
    }
    out.resize(static_cast<std::size_t>(written));
    return out;
}

std::string Base64Encode(std::string_view bytes) {
    return Base64Encode(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

std::string ComputeWebSocketAcceptKey(std::string_view client_key) {
    std::string combined;
    combined.reserve(client_key.size() + kWebSocketGuid.size());
    combined.append(client_key);
    combined.append(kWebSocketGuid);

    std::vector<std::uint8_t> sha1_digest;
    if (!ComputeDigest(EVP_sha1(), combined, sha1_digest)) {
        return {};
    }
    return Base64Encode(sha1_digest.data(), sha1_digest.size());
}

std::string GenerateRandomBase64(std::size_t num_bytes) {
    if (num_bytes == 0) {
        return {};
    }
    std::vector<std::uint8_t> bytes(num_bytes);
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        return {};
    }
    std::string encoded = Base64Encode(bytes.data(), bytes.size());
    OPENSSL_cleanse(bytes.data(), bytes.size());
    return encoded;
}

std::string ComputeObsAuthResponse(
    std::string_view secret,
    std::string_view salt,
    std::string_view challenge) {
    std::string secret_salt;
    secret_salt.reserve(secret.size() + salt.size());
    secret_salt.append(secret);
    secret_salt.append(salt);

    std::vector<std::uint8_t> digest1;
    const bool ok1 = ComputeDigest(EVP_sha256(), secret_salt, digest1);
    ScrubString(secret_salt);
    if (!ok1) {
        return {};
    }

    std::string base64_secret = Base64Encode(digest1.data(), digest1.size());
    OPENSSL_cleanse(digest1.data(), digest1.size());

    std::string challenge_input;
    challenge_input.reserve(base64_secret.size() + challenge.size());
    challenge_input.append(base64_secret);
    challenge_input.append(challenge);
    ScrubString(base64_secret);

    std::vector<std::uint8_t> digest2;
    const bool ok2 = ComputeDigest(EVP_sha256(), challenge_input, digest2);
    ScrubString(challenge_input);
    if (!ok2) {
        return {};
    }

    std::string result = Base64Encode(digest2.data(), digest2.size());
    OPENSSL_cleanse(digest2.data(), digest2.size());
    return result;
}

bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    if (a.empty()) {
        return true;
    }
    return CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

void ScrubString(std::string& value) noexcept {
    if (!value.empty()) {
        OPENSSL_cleanse(value.data(), value.size());
    }
    std::string{}.swap(value);
}

bool ValidateLoopbackBindAddress(std::string_view bind_address) noexcept {
    return bind_address == "127.0.0.1";
}

HttpUpgradeRequest ParseHttpUpgradeRequest(std::string_view raw_http_headers) {
    HttpUpgradeRequest req;
    const std::size_t first_line_end = raw_http_headers.find("\r\n");
    if (first_line_end == std::string_view::npos) {
        req.error_reason = "Missing HTTP request line.";
        return req;
    }

    const std::string_view request_line = raw_http_headers.substr(0, first_line_end);
    const std::size_t sp1 = request_line.find(' ');
    const std::size_t sp2 = (sp1 == std::string_view::npos) ? std::string_view::npos : request_line.find(' ', sp1 + 1);
    if (sp1 == std::string_view::npos || sp2 == std::string_view::npos) {
        req.error_reason = "Malformed HTTP request line.";
        return req;
    }

    req.method = std::string(request_line.substr(0, sp1));
    req.target = std::string(request_line.substr(sp1 + 1, sp2 - sp1 - 1));
    const std::string_view http_version = request_line.substr(sp2 + 1);
    if (req.method != "GET") {
        req.error_reason = "Only GET method is allowed.";
        return req;
    }
    if (http_version != "HTTP/1.1") {
        req.error_reason = "HTTP/1.1 is required.";
        return req;
    }

    std::size_t pos = first_line_end + 2;
    while (pos < raw_http_headers.size()) {
        const std::size_t next = raw_http_headers.find("\r\n", pos);
        const std::string_view line = (next == std::string_view::npos)
            ? raw_http_headers.substr(pos)
            : raw_http_headers.substr(pos, next - pos);
        if (line.empty()) {
            break;
        }
        const std::size_t colon = line.find(':');
        if (colon != std::string_view::npos) {
            const std::string name = LowerAscii(TrimAscii(line.substr(0, colon)));
            const std::string val = TrimAscii(line.substr(colon + 1));
            if (name == "upgrade") {
                req.upgrade = val;
            } else if (name == "connection") {
                req.connection = val;
            } else if (name == "host") {
                req.host = val;
            } else if (name == "origin") {
                req.origin = val;
            } else if (name == "sec-websocket-key") {
                req.sec_websocket_key = val;
            } else if (name == "sec-websocket-version") {
                req.sec_websocket_version = val;
            }
        }
        if (next == std::string_view::npos) {
            break;
        }
        pos = next + 2;
    }

    if (LowerAscii(req.upgrade) != "websocket") {
        req.error_reason = "Missing Upgrade: websocket header.";
        return req;
    }
    if (!ContainsCommaSeparatedToken(req.connection, "upgrade")) {
        req.error_reason = "Missing Connection: Upgrade header.";
        return req;
    }
    if (req.sec_websocket_version != "13") {
        req.error_reason = "Unsupported Sec-WebSocket-Version.";
        return req;
    }
    if (req.sec_websocket_key.empty() || req.sec_websocket_key.size() > 64) {
        req.error_reason = "Invalid Sec-WebSocket-Key.";
        return req;
    }

    req.valid = true;
    return req;
}

std::string BuildHttpUpgradeResponse(std::string_view sec_websocket_key) {
    const std::string accept_key = ComputeWebSocketAcceptKey(sec_websocket_key);
    std::string out;
    out.reserve(192);
    out.append("HTTP/1.1 101 Switching Protocols\r\n");
    out.append("Upgrade: websocket\r\n");
    out.append("Connection: Upgrade\r\n");
    out.append("Sec-WebSocket-Accept: ");
    out.append(accept_key);
    out.append("\r\n\r\n");
    return out;
}

namespace {

bool IsLoopbackAuthority(std::string_view authority) noexcept {
    std::string_view host = authority;
    if (!host.empty() && host.front() == '[') {
        const std::size_t close_bracket = host.find(']');
        if (close_bracket == std::string_view::npos) {
            return false;
        }
        host = host.substr(1, close_bracket - 1);
    } else {
        const std::size_t colon = host.rfind(':');
        if (colon != std::string_view::npos && host.find(':') == colon) {
            host = host.substr(0, colon);
        }
    }
    const std::string lower = LowerAscii(TrimAscii(host));
    return lower == "127.0.0.1" || lower == "localhost" || lower == "::1";
}

bool IsAllowedOriginHeader(std::string_view origin) noexcept {
    const std::string trimmed = TrimAscii(origin);
    if (trimmed.empty()) {
        // Native non-browser WebSocket clients omit the Origin header.
        return true;
    }
    const std::string lower = LowerAscii(trimmed);
    std::size_t scheme_len = 0;
    if (lower.rfind("http://", 0) == 0) {
        scheme_len = 7;
    } else if (lower.rfind("https://", 0) == 0) {
        scheme_len = 8;
    } else {
        return false;
    }
    std::string_view rest(lower.data() + scheme_len, lower.size() - scheme_len);
    const std::size_t slash = rest.find('/');
    if (slash != std::string_view::npos) {
        rest = rest.substr(0, slash);
    }
    return IsLoopbackAuthority(rest);
}

} // namespace

bool IsLoopbackWebSocketRequest(const HttpUpgradeRequest& req) noexcept {
    if (!req.host.empty() && !IsLoopbackAuthority(req.host)) {
        return false;
    }
    return IsAllowedOriginHeader(req.origin);
}

std::string BuildHttpErrorResponse(int status_code, std::string_view reason) {
    std::string status_text = "Bad Request";
    if (status_code == 403) {
        status_text = "Forbidden";
    } else if (status_code == 431) {
        status_text = "Request Header Fields Too Large";
    } else if (status_code == 503) {
        status_text = "Service Unavailable";
    }
    std::string body(reason);
    std::string out;
    out.reserve(160 + body.size());
    out.append("HTTP/1.1 ");
    out.append(std::to_string(status_code));
    out.push_back(' ');
    out.append(status_text);
    out.append("\r\nConnection: close\r\nContent-Type: text/plain\r\nContent-Length: ");
    out.append(std::to_string(body.size()));
    out.append("\r\n\r\n");
    out.append(body);
    return out;
}

FrameFeedStatus WsFrameDecoder::Feed(
    const std::uint8_t* data,
    std::size_t size,
    std::vector<DecodedWsMessage>& out_messages,
    bool require_masked,
    std::size_t max_frame_bytes) {
    out_messages.clear();
    if (size > 0 && data != nullptr) {
        if (buffer_.size() + size > max_frame_bytes * 2 + 64) {
            return FrameFeedStatus::MessageTooBig;
        }
        buffer_.insert(buffer_.end(), data, data + size);
    }

    std::size_t offset = 0;
    while (offset + 2 <= buffer_.size()) {
        const std::uint8_t b0 = buffer_[offset];
        const std::uint8_t b1 = buffer_[offset + 1];
        const bool fin = (b0 & 0x80u) != 0;
        const std::uint8_t rsv = static_cast<std::uint8_t>(b0 & 0x70u);
        const std::uint8_t opcode = static_cast<std::uint8_t>(b0 & 0x0Fu);
        const bool masked = (b1 & 0x80u) != 0;
        std::uint64_t payload_len = static_cast<std::uint64_t>(b1 & 0x7Fu);

        if (rsv != 0) {
            return FrameFeedStatus::ProtocolError;
        }
        if (require_masked && !masked) {
            return FrameFeedStatus::ProtocolError;
        }
        const bool is_control = (opcode & 0x08u) != 0;
        if (is_control) {
            if (!fin || payload_len > 125u) {
                return FrameFeedStatus::ProtocolError;
            }
            if (opcode != 0x8u && opcode != 0x9u && opcode != 0xAu) {
                return FrameFeedStatus::ProtocolError;
            }
        } else {
            if (opcode != 0x0u && opcode != 0x1u && opcode != 0x2u) {
                return FrameFeedStatus::ProtocolError;
            }
            if (opcode == 0x0u && !in_fragment_) {
                return FrameFeedStatus::ProtocolError;
            }
            if (opcode != 0x0u && in_fragment_) {
                return FrameFeedStatus::ProtocolError;
            }
        }

        std::size_t header_len = 2;
        if (payload_len == 126u) {
            if (offset + header_len + 2 > buffer_.size()) {
                break;
            }
            payload_len = (static_cast<std::uint64_t>(buffer_[offset + 2]) << 8) |
                static_cast<std::uint64_t>(buffer_[offset + 3]);
            header_len += 2;
        } else if (payload_len == 127u) {
            if (offset + header_len + 8 > buffer_.size()) {
                break;
            }
            if ((buffer_[offset + 2] & 0x80u) != 0) {
                return FrameFeedStatus::ProtocolError;
            }
            payload_len = 0;
            for (std::size_t i = 0; i < 8; ++i) {
                payload_len = (payload_len << 8) | static_cast<std::uint64_t>(buffer_[offset + 2 + i]);
            }
            header_len += 8;
        }

        if (payload_len > max_frame_bytes) {
            return FrameFeedStatus::MessageTooBig;
        }

        std::array<std::uint8_t, 4> mask_key{};
        if (masked) {
            if (offset + header_len + 4 > buffer_.size()) {
                break;
            }
            std::memcpy(mask_key.data(), buffer_.data() + offset + header_len, 4);
            header_len += 4;
        }

        const std::size_t frame_payload_len = static_cast<std::size_t>(payload_len);
        if (offset + header_len + frame_payload_len > buffer_.size()) {
            break;
        }

        std::string decoded(frame_payload_len, '\0');
        const std::uint8_t* raw_payload = buffer_.data() + offset + header_len;
        if (masked) {
            for (std::size_t i = 0; i < frame_payload_len; ++i) {
                decoded[i] = static_cast<char>(raw_payload[i] ^ mask_key[i & 3u]);
            }
        } else if (frame_payload_len > 0) {
            std::memcpy(decoded.data(), raw_payload, frame_payload_len);
        }

        offset += header_len + frame_payload_len;

        if (is_control) {
            out_messages.push_back(DecodedWsMessage{opcode, std::move(decoded)});
            continue;
        }

        if (fin && !in_fragment_) {
            out_messages.push_back(DecodedWsMessage{opcode, std::move(decoded)});
            continue;
        }

        if (!in_fragment_) {
            in_fragment_ = true;
            fragment_opcode_ = opcode;
            fragment_payload_.clear();
        }
        if (fragment_payload_.size() + decoded.size() > max_frame_bytes) {
            return FrameFeedStatus::MessageTooBig;
        }
        fragment_payload_.append(decoded);
        if (fin) {
            out_messages.push_back(DecodedWsMessage{fragment_opcode_, std::move(fragment_payload_)});
            fragment_payload_.clear();
            fragment_opcode_ = 0;
            in_fragment_ = false;
        }
    }

    if (offset > 0) {
        if (offset >= buffer_.size()) {
            buffer_.clear();
        } else {
            buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(offset));
        }
    }
    return FrameFeedStatus::Ok;
}

void WsFrameDecoder::ReleaseMemory() noexcept {
    std::vector<std::uint8_t>{}.swap(buffer_);
    std::string{}.swap(fragment_payload_);
    in_fragment_ = false;
    fragment_opcode_ = 0;
}

std::string EncodeServerFrame(std::uint8_t opcode, std::string_view payload) {
    std::string out;
    const std::size_t len = payload.size();
    out.reserve(len + 10);
    out.push_back(static_cast<char>(0x80u | (opcode & 0x0Fu)));
    if (len <= 125u) {
        out.push_back(static_cast<char>(len));
    } else if (len <= 65535u) {
        out.push_back(static_cast<char>(126u));
        out.push_back(static_cast<char>((len >> 8) & 0xFFu));
        out.push_back(static_cast<char>(len & 0xFFu));
    } else {
        out.push_back(static_cast<char>(127u));
        const std::uint64_t ulen = static_cast<std::uint64_t>(len);
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<char>((ulen >> shift) & 0xFFu));
        }
    }
    if (!payload.empty()) {
        out.append(payload);
    }
    return out;
}

std::string EncodeCloseFrame(std::uint16_t code, std::string_view reason) {
    constexpr std::size_t kMaxCloseReasonBytes = 123;
    const std::size_t reason_len = std::min(reason.size(), kMaxCloseReasonBytes);
    std::string payload;
    payload.reserve(2 + reason_len);
    payload.push_back(static_cast<char>((code >> 8) & 0xFFu));
    payload.push_back(static_cast<char>(code & 0xFFu));
    if (reason_len > 0) {
        payload.append(reason.substr(0, reason_len));
    }
    return EncodeServerFrame(0x8u, payload);
}

nlohmann::json MakeHelloEnvelope(std::string_view salt, std::string_view challenge) {
    return nlohmann::json{
        {"op", static_cast<int>(OpCode::Hello)},
        {"d", {
            {"obsWebSocketVersion", "5.0.0-cohavora"},
            {"rpcVersion", kProtocolRpcVersion},
            {"authentication", {
                {"challenge", challenge},
                {"salt", salt}
            }}
        }}
    };
}

nlohmann::json MakeIdentifiedEnvelope(int negotiated_rpc_version) {
    return nlohmann::json{
        {"op", static_cast<int>(OpCode::Identified)},
        {"d", {
            {"negotiatedRpcVersion", negotiated_rpc_version}
        }}
    };
}

nlohmann::json MakeEventEnvelope(
    std::string_view event_type,
    std::uint32_t event_intent,
    const nlohmann::json& event_data) {
    return nlohmann::json{
        {"op", static_cast<int>(OpCode::Event)},
        {"d", {
            {"eventType", event_type},
            {"eventIntent", event_intent},
            {"eventData", event_data.is_null() ? nlohmann::json::object() : event_data}
        }}
    };
}

nlohmann::json MakeRequestResponseEnvelope(
    std::string_view request_type,
    std::string_view request_id,
    RequestStatusCode code,
    bool result,
    std::string_view comment,
    const nlohmann::json& response_data) {
    nlohmann::json status{
        {"result", result},
        {"code", static_cast<int>(code)}
    };
    if (!comment.empty()) {
        status["comment"] = comment;
    }
    return nlohmann::json{
        {"op", static_cast<int>(OpCode::RequestResponse)},
        {"d", {
            {"requestType", request_type},
            {"requestId", request_id},
            {"requestStatus", std::move(status)},
            {"responseData", response_data.is_null() ? nlohmann::json::object() : response_data}
        }}
    };
}

nlohmann::json MakeRequestBatchResponseEnvelope(
    std::string_view request_id,
    const nlohmann::json& results_array) {
    return nlohmann::json{
        {"op", static_cast<int>(OpCode::RequestBatchResponse)},
        {"d", {
            {"requestId", request_id},
            {"results", results_array.is_array() ? results_array : nlohmann::json::array()}
        }}
    };
}

} // namespace cohavora::automation
