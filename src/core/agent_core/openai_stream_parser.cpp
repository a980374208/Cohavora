// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/openai_stream_parser.h"

#include "src/core/security/safe_log_redactor.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>

namespace cohavora::agent_core {
namespace {

unsigned char ToLowerChar(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

std::string ToLowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) out.push_back(static_cast<char>(ToLowerChar(static_cast<unsigned char>(ch))));
    return out;
}

std::string ToUpperCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        out.push_back(static_cast<char>((ch >= 'a' && ch <= 'z') ? (ch - 'a' + 'A') : ch));
    }
    return out;
}

bool ContainsInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (ToLowerChar(static_cast<unsigned char>(haystack[i + j])) !=
                ToLowerChar(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

bool StartsWithAscii(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

std::string TrimAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

std::string ExtractContentText(const nlohmann::json& val) {
    if (val.is_string()) {
        return val.get<std::string>();
    }
    if (!val.is_array()) {
        return {};
    }
    std::string combined;
    for (const auto& item : val) {
        if (!item.is_object()) continue;
        if (item.contains("text") && item["text"].is_string()) {
            combined.append(item["text"].get<std::string>());
        } else if (item.contains("content") && item["content"].is_string()) {
            combined.append(item["content"].get<std::string>());
        }
    }
    return combined;
}

std::string ExtractJsonErrorText(const nlohmann::json& root) {
    if (!root.is_object()) return {};
    if (root.contains("error") && !root["error"].is_null()) {
        const auto& err = root["error"];
        if (err.is_string()) return err.get<std::string>();
        if (err.is_object()) {
            for (const char* k : {"message", "detail", "code"}) {
                if (err.contains(k) && err[k].is_string()) {
                    const std::string v = err[k].get<std::string>();
                    if (!v.empty()) return v;
                }
            }
        }
    }
    for (const char* k : {"message", "detail"}) {
        if (root.contains(k) && root[k].is_string()) {
            const std::string v = root[k].get<std::string>();
            if (!v.empty()) return v;
        }
    }
    return {};
}

int64_t ReadInt64Any(const nlohmann::json& obj, std::initializer_list<const char*> keys) noexcept {
    if (!obj.is_object()) return 0;
    for (const char* k : keys) {
        if (!obj.contains(k)) continue;
        const auto& v = obj[k];
        if (v.is_number_integer()) return v.get<int64_t>();
        if (v.is_number_unsigned()) return static_cast<int64_t>(v.get<uint64_t>());
    }
    return 0;
}

AiTokenUsage ExtractUsage(const nlohmann::json& root) {
    AiTokenUsage u;
    if (!root.is_object()) return u;
    if (root.contains("usage") && root["usage"].is_object()) {
        const auto& j = root["usage"];
        u.present = true;
        u.input_tokens = ReadInt64Any(j, {"prompt_tokens", "input_tokens"});
        u.output_tokens = ReadInt64Any(j, {"completion_tokens", "output_tokens"});
        u.total_tokens = ReadInt64Any(j, {"total_tokens"});
        if (j.contains("completion_tokens_details") && j["completion_tokens_details"].is_object()) {
            u.reasoning_tokens = ReadInt64Any(j["completion_tokens_details"], {"reasoning_tokens"});
        } else if (j.contains("output_tokens_details") && j["output_tokens_details"].is_object()) {
            u.reasoning_tokens = ReadInt64Any(j["output_tokens_details"], {"reasoning_tokens"});
        }
        if (u.total_tokens == 0) u.total_tokens = u.input_tokens + u.output_tokens;
        return u;
    }
    if (root.contains("usageMetadata") && root["usageMetadata"].is_object()) {
        const auto& j = root["usageMetadata"];
        u.present = true;
        u.input_tokens = ReadInt64Any(j, {"promptTokenCount"});
        u.output_tokens = ReadInt64Any(j, {"candidatesTokenCount"});
        u.total_tokens = ReadInt64Any(j, {"totalTokenCount"});
        u.reasoning_tokens = ReadInt64Any(j, {"thoughtsTokenCount"});
        if (u.total_tokens == 0) u.total_tokens = u.input_tokens + u.output_tokens;
        return u;
    }
    return u;
}

bool IsGeminiBlockFinishReason(std::string_view reason) noexcept {
    return reason == "SAFETY" || reason == "PROHIBITED_CONTENT" ||
           reason == "BLOCKLIST" || reason == "SPII" ||
           reason == "MALFORMED_FUNCTION_CALL";
}

nlohmann::json SanitizeGeminiSchema(const nlohmann::json& schema) {
    if (schema.is_array()) {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& item : schema) arr.push_back(SanitizeGeminiSchema(item));
        return arr;
    }
    if (!schema.is_object()) return schema;
    nlohmann::json out = nlohmann::json::object();
    for (auto it = schema.begin(); it != schema.end(); ++it) {
        const std::string& k = it.key();
        if (k == "additionalProperties" || k == "$schema" || k == "$id" || k == "default") {
            continue;
        }
        if (k == "type" && it.value().is_string()) {
            out[k] = ToUpperCopy(it.value().get<std::string>());
        } else {
            out[k] = SanitizeGeminiSchema(it.value());
        }
    }
    return out;
}

} // namespace

SseEventFramer::SseEventFramer(size_t max_buffer_bytes, size_t max_event_bytes) noexcept
    : max_buffer_bytes_(max_buffer_bytes),
      max_event_bytes_(max_event_bytes) {}

bool SseEventFramer::Feed(
    const char* bytes,
    size_t len,
    std::vector<SseEvent>& out_events,
    std::string* out_error) {
    if (!bytes || len == 0) return true;

    size_t start_offset = 0;
    if (pending_cr_) {
        pending_cr_ = false;
        if (bytes[0] == '\n') {
            start_offset = 1;
        }
    }
    if (start_offset < len) {
        const size_t add_len = len - start_offset;
        if (buffer_.size() + add_len > max_buffer_bytes_) {
            if (out_error) *out_error = "SSE frame buffer exceeded maximum allowed size.";
            return false;
        }
        buffer_.append(bytes + start_offset, add_len);
    }

    if (!has_data_ && current_event_.empty() && current_id_.empty() &&
        buffer_.size() >= 3 &&
        static_cast<unsigned char>(buffer_[0]) == 0xEFu &&
        static_cast<unsigned char>(buffer_[1]) == 0xBBu &&
        static_cast<unsigned char>(buffer_[2]) == 0xBFu) {
        buffer_.erase(0, 3);
    }

    bool overflow = false;
    size_t line_start = 0;
    const size_t total = buffer_.size();
    for (size_t i = 0; i < total; ++i) {
        const char ch = buffer_[i];
        if (ch == '\r' || ch == '\n') {
            ProcessLine(std::string_view(buffer_).substr(line_start, i - line_start),
                        out_events, out_error, overflow);
            if (overflow) return false;
            if (ch == '\r') {
                if (i + 1 < total) {
                    if (buffer_[i + 1] == '\n') ++i;
                } else {
                    pending_cr_ = true;
                }
            }
            line_start = i + 1;
        }
    }
    if (line_start > 0) {
        buffer_.erase(0, line_start);
    }
    return true;
}

void SseEventFramer::Flush(std::vector<SseEvent>& out_events) {
    if (!buffer_.empty()) {
        bool overflow = false;
        ProcessLine(buffer_, out_events, nullptr, overflow);
        buffer_.clear();
        pending_cr_ = false;
    }
    FlushCurrentEvent(out_events);
}

void SseEventFramer::Reset() {
    std::string{}.swap(buffer_);
    current_event_.clear();
    std::string{}.swap(current_data_);
    current_id_.clear();
    has_data_ = false;
    pending_cr_ = false;
}

void SseEventFramer::ProcessLine(
    std::string_view line,
    std::vector<SseEvent>& out_events,
    std::string* out_error,
    bool& overflow) {
    if (line.empty()) {
        FlushCurrentEvent(out_events);
        return;
    }
    if (line[0] == ':') {
        return;
    }
    const size_t colon = line.find(':');
    const std::string_view field = (colon == std::string_view::npos) ? line : line.substr(0, colon);
    std::string_view value = (colon == std::string_view::npos) ? std::string_view() : line.substr(colon + 1);
    if (!value.empty() && value[0] == ' ') {
        value.remove_prefix(1);
    }

    if (field == "data") {
        const size_t extra = (has_data_ ? 1u : 0u) + value.size();
        if (current_data_.size() + extra > max_event_bytes_) {
            overflow = true;
            if (out_error) *out_error = "SSE event payload exceeded maximum allowed size.";
            return;
        }
        if (has_data_) current_data_.push_back('\n');
        current_data_.append(value);
        has_data_ = true;
    } else if (field == "event") {
        current_event_.assign(value);
    } else if (field == "id") {
        if (value.find('\0') == std::string_view::npos) {
            current_id_.assign(value);
        }
    }
}

void SseEventFramer::FlushCurrentEvent(std::vector<SseEvent>& out_events) {
    if (!has_data_) {
        current_event_.clear();
        current_data_.clear();
        return;
    }
    SseEvent ev;
    ev.event = std::move(current_event_);
    ev.data = std::move(current_data_);
    ev.id = current_id_;
    out_events.push_back(std::move(ev));
    current_event_.clear();
    current_data_.clear();
    has_data_ = false;
}

void ThinkTagStreamFilter::Feed(
    std::string_view input,
    std::string& out_text,
    std::string& out_reasoning) {
    if (input.empty()) return;
    if (buf_.empty() && !in_think_ && input.find('<') == std::string_view::npos) {
        out_text.append(input);
        return;
    }
    buf_.append(input);
    static constexpr std::string_view kOpen = "<think>";
    static constexpr std::string_view kClose = "</think>";

    while (!buf_.empty()) {
        const std::string_view tag = in_think_ ? kClose : kOpen;
        const size_t pos = buf_.find(tag);
        if (pos != std::string::npos) {
            std::string& dest = in_think_ ? out_reasoning : out_text;
            dest.append(buf_, 0, pos);
            buf_.erase(0, pos + tag.size());
            in_think_ = !in_think_;
            continue;
        }
        const size_t max_prefix = (std::min)(tag.size() - 1, buf_.size());
        size_t keep_suffix = 0;
        for (size_t len = max_prefix; len >= 1; --len) {
            if (std::string_view(buf_).substr(buf_.size() - len) == tag.substr(0, len)) {
                keep_suffix = len;
                break;
            }
        }
        const size_t emit_len = buf_.size() - keep_suffix;
        if (emit_len > 0) {
            std::string& dest = in_think_ ? out_reasoning : out_text;
            dest.append(buf_, 0, emit_len);
            buf_.erase(0, emit_len);
        }
        break;
    }
}

void ThinkTagStreamFilter::Flush(std::string& out_text, std::string& out_reasoning) {
    if (buf_.empty()) return;
    std::string& dest = in_think_ ? out_reasoning : out_text;
    dest.append(buf_);
    buf_.clear();
}

void ThinkTagStreamFilter::Reset() {
    buf_.clear();
    in_think_ = false;
}

AiStreamSessionParser::AiStreamSessionParser(
    AiApiDialect dialect,
    std::string_view content_type,
    size_t max_event_bytes)
    : dialect_(dialect),
      framer_(kMaxNonStreamingResponseBytes, max_event_bytes) {
    if (!content_type.empty() &&
        !ContainsInsensitive(content_type, "text/event-stream") &&
        ContainsInsensitive(content_type, "json")) {
        reading_json_fallback_ = true;
    }
}

bool AiStreamSessionParser::FeedChunk(
    const char* bytes,
    size_t len,
    std::vector<AiStreamDelta>& out_deltas,
    std::string* out_error) {
    if (!bytes || len == 0) return true;

    if (!stream_started_) {
        stream_started_ = true;
        if (!reading_json_fallback_) {
            size_t p = 0;
            if (len >= 3 &&
                static_cast<unsigned char>(bytes[0]) == 0xEFu &&
                static_cast<unsigned char>(bytes[1]) == 0xBBu &&
                static_cast<unsigned char>(bytes[2]) == 0xBFu) {
                p = 3;
            }
            while (p < len && std::isspace(static_cast<unsigned char>(bytes[p])) != 0) ++p;
            if (p < len && bytes[p] == '{') {
                reading_json_fallback_ = true;
            }
        }
    }

    if (reading_json_fallback_) {
        if (json_fallback_buf_.size() + len > kMaxNonStreamingResponseBytes) {
            if (out_error) *out_error = "Non-streaming JSON response exceeded 4 MiB limit.";
            return false;
        }
        json_fallback_buf_.append(bytes, len);
        return true;
    }

    std::vector<SseEvent> events;
    if (!framer_.Feed(bytes, len, events, out_error)) {
        return false;
    }
    for (const auto& ev : events) {
        HandleSseEvent(ev, out_deltas);
    }
    return true;
}

void AiStreamSessionParser::FinalizeAccumulatedToolCalls(std::vector<AiToolCall>& out) {
    out.clear();
    std::sort(tool_acc_.begin(), tool_acc_.end(),
              [](const ToolCallAcc& a, const ToolCallAcc& b) { return a.index < b.index; });
    for (const auto& acc : tool_acc_) {
        if (acc.name.empty()) continue;
        AiToolCall tc;
        tc.id = acc.id.empty() ? ("call_" + std::to_string(++generated_call_seq_)) : acc.id;
        tc.name = acc.name;
        tc.arguments_json = acc.arguments.empty() ? std::string("{}") : acc.arguments;
        tc.provider_call_id = acc.provider_call_id;
        out.push_back(std::move(tc));
    }
    final_tool_calls_ = out;
}

void AiStreamSessionParser::Finish(std::vector<AiStreamDelta>& out_deltas) {
    if (reading_json_fallback_) {
        AiStreamDelta delta;
        delta.used_json_fallback = true;
        delta.is_done = true;
        if (!ExtractNonStreamingJson(json_fallback_buf_, dialect_, delta) &&
            delta.error_message.empty()) {
            delta.error_message = "Invalid JSON response from agent endpoint.";
        }
        final_tool_calls_ = delta.tool_calls;
        final_thinking_blocks_ = delta.thinking_blocks;
        latest_finish_reason_ = delta.finish_reason;
        latest_usage_ = delta.usage;
        out_deltas.push_back(std::move(delta));
        std::string{}.swap(json_fallback_buf_);
        return;
    }

    std::vector<SseEvent> residual;
    framer_.Flush(residual);
    for (const auto& ev : residual) {
        HandleSseEvent(ev, out_deltas);
    }

    std::string tail_text;
    std::string tail_reasoning;
    think_filter_.Flush(tail_text, tail_reasoning);
    if (!tail_text.empty() || !tail_reasoning.empty() ||
        !tool_acc_.empty() || !final_thinking_blocks_.empty()) {
        AiStreamDelta tail;
        tail.text_delta = std::move(tail_text);
        tail.reasoning_delta = std::move(tail_reasoning);
        tail.finish_reason = latest_finish_reason_;
        tail.usage = latest_usage_;
        tail.is_done = true;
        if (!tool_acc_.empty()) {
            FinalizeAccumulatedToolCalls(tail.tool_calls);
        }
        tail.thinking_blocks = final_thinking_blocks_;
        out_deltas.push_back(std::move(tail));
    }
}

void AiStreamSessionParser::HandleSseEvent(
    const SseEvent& ev,
    std::vector<AiStreamDelta>& out_deltas) {
    const std::string data = TrimAscii(ev.data);
    if (data.empty()) return;
    if (data == "[DONE]") {
        AiStreamDelta done_delta;
        done_delta.is_done = true;
        done_delta.finish_reason = latest_finish_reason_;
        done_delta.usage = latest_usage_;
        think_filter_.Flush(done_delta.text_delta, done_delta.reasoning_delta);
        if (!tool_acc_.empty()) {
            FinalizeAccumulatedToolCalls(done_delta.tool_calls);
        }
        done_delta.thinking_blocks = final_thinking_blocks_;
        out_deltas.push_back(std::move(done_delta));
        return;
    }

    auto root = nlohmann::json::parse(data, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return;
    }

    AiStreamDelta delta;
    if (const std::string err = ExtractJsonErrorText(root); !err.empty()) {
        delta.error_message = security::RedactLogText(err);
        delta.is_done = true;
        out_deltas.push_back(std::move(delta));
        return;
    }

    delta.usage = ExtractUsage(root);
    if (delta.usage.present) {
        latest_usage_ = delta.usage;
    }

    const std::string root_type = (root.contains("type") && root["type"].is_string())
        ? root["type"].get<std::string>()
        : std::string();

    if (dialect_ != AiApiDialect::OpenAiResponsesSse &&
        (StartsWithAscii(ev.event, "response.") || StartsWithAscii(root_type, "response."))) {
        dialect_ = AiApiDialect::OpenAiResponsesSse;
        delta.switched_to_responses = true;
    }

    auto find_or_create_tool_acc = [&](int32_t idx) -> ToolCallAcc& {
        for (auto& a : tool_acc_) {
            if (a.index == idx) return a;
        }
        tool_acc_.push_back(ToolCallAcc{idx, {}, {}, {}, {}, false});
        return tool_acc_.back();
    };

    if (dialect_ == AiApiDialect::OpenAiResponsesSse) {
        const std::string ev_type = !ev.event.empty() ? ev.event : root_type;
        if (ev_type == "response.output_text.delta" &&
            root.contains("delta") && root["delta"].is_string()) {
            think_filter_.Feed(root["delta"].get<std::string>(), delta.text_delta, delta.reasoning_delta);
        } else if ((ev_type == "response.reasoning_summary_text.delta" ||
                    ev_type == "response.reasoning_text.delta" ||
                    ev_type == "response.reasoning.delta") &&
                   root.contains("delta") && root["delta"].is_string()) {
            delta.reasoning_delta = root["delta"].get<std::string>();
        } else if (ev_type == "response.output_item.added" &&
                   root.contains("item") && root["item"].is_object()) {
            const auto& item = root["item"];
            if (item.contains("type") && item["type"].is_string() &&
                item["type"].get<std::string>() == "function_call") {
                const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
                auto& acc = find_or_create_tool_acc(idx);
                if (item.contains("call_id") && item["call_id"].is_string()) {
                    acc.id = item["call_id"].get<std::string>();
                } else if (item.contains("id") && item["id"].is_string()) {
                    acc.id = item["id"].get<std::string>();
                }
                if (item.contains("name") && item["name"].is_string()) {
                    acc.name = item["name"].get<std::string>();
                }
            }
        } else if (ev_type == "response.function_call_arguments.delta" &&
                   root.contains("delta") && root["delta"].is_string()) {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
            auto& acc = find_or_create_tool_acc(idx);
            acc.arguments.append(root["delta"].get<std::string>());
            acc.has_delta = true;
        } else if (ev_type == "response.function_call_arguments.done" &&
                   root.contains("arguments") && root["arguments"].is_string()) {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
            auto& acc = find_or_create_tool_acc(idx);
            acc.arguments = root["arguments"].get<std::string>();
            acc.has_delta = true;
        } else if (ev_type == "response.completed" || ev_type == "response.done") {
            if (root.contains("response") && root["response"].is_object()) {
                const auto& resp = root["response"];
                if (const auto ru = ExtractUsage(resp); ru.present) {
                    delta.usage = ru;
                    latest_usage_ = ru;
                }
                if (resp.contains("output") && resp["output"].is_array() && tool_acc_.empty()) {
                    int32_t idx = 0;
                    for (const auto& item : resp["output"]) {
                        if (item.is_object() && item.contains("type") &&
                            item["type"].is_string() && item["type"].get<std::string>() == "function_call") {
                            auto& acc = find_or_create_tool_acc(idx);
                            if (item.contains("call_id") && item["call_id"].is_string()) {
                                acc.id = item["call_id"].get<std::string>();
                            } else if (item.contains("id") && item["id"].is_string()) {
                                acc.id = item["id"].get<std::string>();
                            }
                            if (item.contains("name") && item["name"].is_string()) {
                                acc.name = item["name"].get<std::string>();
                            }
                            if (item.contains("arguments") && item["arguments"].is_string()) {
                                acc.arguments = item["arguments"].get<std::string>();
                            }
                        }
                        ++idx;
                    }
                }
            }
            think_filter_.Flush(delta.text_delta, delta.reasoning_delta);
            delta.is_done = true;
            delta.finish_reason = "completed";
            latest_finish_reason_ = delta.finish_reason;
            FinalizeAccumulatedToolCalls(delta.tool_calls);
        }
    } else if (dialect_ == AiApiDialect::AnthropicMessagesSse) {
        const std::string ev_type = !ev.event.empty() ? ev.event : root_type;
        if (ev_type == "content_block_start" &&
            root.contains("content_block") && root["content_block"].is_object()) {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"index"}));
            const auto& cb = root["content_block"];
            const std::string ctype = (cb.contains("type") && cb["type"].is_string())
                ? cb["type"].get<std::string>()
                : std::string();
            if (ctype == "tool_use") {
                auto& acc = find_or_create_tool_acc(idx);
                if (cb.contains("id") && cb["id"].is_string()) acc.id = cb["id"].get<std::string>();
                if (cb.contains("name") && cb["name"].is_string()) acc.name = cb["name"].get<std::string>();
                if (cb.contains("input") && cb["input"].is_object()) acc.arguments = cb["input"].dump();
            } else if (ctype == "thinking" || ctype == "redacted_thinking") {
                AnthropicBlockAcc b;
                b.index = idx;
                b.type = ctype;
                if (cb.contains("thinking") && cb["thinking"].is_string()) {
                    b.thinking_text = cb["thinking"].get<std::string>();
                    delta.reasoning_delta = b.thinking_text;
                }
                if (cb.contains("signature") && cb["signature"].is_string()) {
                    b.signature = cb["signature"].get<std::string>();
                }
                if (cb.contains("data") && cb["data"].is_string()) {
                    b.redacted_data = cb["data"].get<std::string>();
                }
                block_acc_.push_back(std::move(b));
            }
        } else if (ev_type == "content_block_delta" &&
                   root.contains("delta") && root["delta"].is_object()) {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"index"}));
            const auto& d = root["delta"];
            const std::string dtype = (d.contains("type") && d["type"].is_string())
                ? d["type"].get<std::string>()
                : std::string();
            if (dtype == "text_delta" && d.contains("text") && d["text"].is_string()) {
                think_filter_.Feed(d["text"].get<std::string>(), delta.text_delta, delta.reasoning_delta);
            } else if (dtype == "thinking_delta" && d.contains("thinking") && d["thinking"].is_string()) {
                const std::string piece = d["thinking"].get<std::string>();
                delta.reasoning_delta = piece;
                for (auto& b : block_acc_) {
                    if (b.index == idx) b.thinking_text.append(piece);
                }
            } else if (dtype == "signature_delta" && d.contains("signature") && d["signature"].is_string()) {
                const std::string sig = d["signature"].get<std::string>();
                for (auto& b : block_acc_) {
                    if (b.index == idx) b.signature.append(sig);
                }
            } else if (dtype == "input_json_delta" && d.contains("partial_json") && d["partial_json"].is_string()) {
                auto& acc = find_or_create_tool_acc(idx);
                if (!acc.has_delta) {
                    acc.arguments.clear();
                    acc.has_delta = true;
                }
                acc.arguments.append(d["partial_json"].get<std::string>());
            }
        } else if (ev_type == "content_block_stop") {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"index"}));
            for (size_t i = 0; i < block_acc_.size(); ++i) {
                if (block_acc_[i].index == idx) {
                    AiThinkingBlock blk;
                    blk.kind = block_acc_[i].type;
                    blk.text = (blk.kind == "redacted_thinking")
                        ? block_acc_[i].redacted_data
                        : block_acc_[i].thinking_text;
                    blk.signature = block_acc_[i].signature;
                    final_thinking_blocks_.push_back(blk);
                    delta.thinking_blocks.push_back(std::move(blk));
                    block_acc_.erase(block_acc_.begin() + static_cast<ptrdiff_t>(i));
                    break;
                }
            }
        } else if (ev_type == "message_delta" &&
                   root.contains("delta") && root["delta"].is_object()) {
            const auto& d = root["delta"];
            if (d.contains("stop_reason") && d["stop_reason"].is_string()) {
                delta.finish_reason = d["stop_reason"].get<std::string>();
                latest_finish_reason_ = delta.finish_reason;
            }
        } else if (ev_type == "message_stop") {
            think_filter_.Flush(delta.text_delta, delta.reasoning_delta);
            delta.is_done = true;
            delta.finish_reason = latest_finish_reason_;
            FinalizeAccumulatedToolCalls(delta.tool_calls);
            delta.thinking_blocks = final_thinking_blocks_;
        }
    } else if (dialect_ == AiApiDialect::GeminiGenerateContentSse) {
        if (root.contains("candidates") && root["candidates"].is_array() && !root["candidates"].empty()) {
            const auto& c = root["candidates"][0];
            if (c.is_object()) {
                if (c.contains("finishReason") && c["finishReason"].is_string()) {
                    delta.finish_reason = c["finishReason"].get<std::string>();
                    latest_finish_reason_ = delta.finish_reason;
                }
                if (c.contains("content") && c["content"].is_object() &&
                    c["content"].contains("parts") && c["content"]["parts"].is_array()) {
                    std::string raw_text;
                    for (const auto& part : c["content"]["parts"]) {
                        if (!part.is_object()) continue;
                        const bool is_thought = part.contains("thought") &&
                                                part["thought"].is_boolean() &&
                                                part["thought"].get<bool>();
                        if (part.contains("text") && part["text"].is_string()) {
                            const std::string t = part["text"].get<std::string>();
                            if (is_thought) {
                                delta.reasoning_delta.append(t);
                            } else {
                                raw_text.append(t);
                            }
                        }
                        if (part.contains("thoughtSignature") && part["thoughtSignature"].is_string()) {
                            AiThinkingBlock tb;
                            tb.kind = "gemini_thought";
                            tb.signature = part["thoughtSignature"].get<std::string>();
                            final_thinking_blocks_.push_back(tb);
                            delta.thinking_blocks.push_back(std::move(tb));
                        }
                        if (part.contains("functionCall") && part["functionCall"].is_object()) {
                            const auto& fc = part["functionCall"];
                            const int32_t next_idx = static_cast<int32_t>(tool_acc_.size());
                            auto& acc = find_or_create_tool_acc(next_idx);
                            if (fc.contains("id") && fc["id"].is_string()) {
                                acc.id = fc["id"].get<std::string>();
                                acc.provider_call_id = acc.id;
                            }
                            if (fc.contains("name") && fc["name"].is_string()) {
                                acc.name = fc["name"].get<std::string>();
                            }
                            if (fc.contains("args")) {
                                acc.arguments = fc["args"].dump();
                            }
                        }
                    }
                    if (!raw_text.empty()) {
                        if (delta.reasoning_delta.empty()) {
                            think_filter_.Feed(raw_text, delta.text_delta, delta.reasoning_delta);
                        } else {
                            delta.text_delta = std::move(raw_text);
                        }
                    }
                }
            }
        }
        if (delta.text_delta.empty() && tool_acc_.empty()) {
            if (root.contains("promptFeedback") && root["promptFeedback"].is_object() &&
                root["promptFeedback"].contains("blockReason") &&
                root["promptFeedback"]["blockReason"].is_string()) {
                delta.error_message = "Gemini blocked prompt: " +
                    root["promptFeedback"]["blockReason"].get<std::string>();
            } else if (IsGeminiBlockFinishReason(delta.finish_reason)) {
                delta.error_message = "Gemini stopped due to " + delta.finish_reason;
            }
        }
    } else {
        // OpenAI Chat Completions SSE
        if (root.contains("choices") && root["choices"].is_array() && !root["choices"].empty()) {
            const auto& first = root["choices"][0];
            if (first.is_object()) {
                if (first.contains("finish_reason") && first["finish_reason"].is_string()) {
                    delta.finish_reason = first["finish_reason"].get<std::string>();
                    latest_finish_reason_ = delta.finish_reason;
                }
                std::string raw_text;
                if (first.contains("delta") && first["delta"].is_object()) {
                    const auto& d = first["delta"];
                    if (d.contains("reasoning_content") && d["reasoning_content"].is_string()) {
                        delta.reasoning_delta = d["reasoning_content"].get<std::string>();
                    } else if (d.contains("reasoning") && d["reasoning"].is_string()) {
                        delta.reasoning_delta = d["reasoning"].get<std::string>();
                    }
                    if (d.contains("content")) {
                        raw_text = ExtractContentText(d["content"]);
                    }
                    if (raw_text.empty() && d.contains("text") && d["text"].is_string()) {
                        raw_text = d["text"].get<std::string>();
                    }
                    if (d.contains("tool_calls") && d["tool_calls"].is_array()) {
                        int32_t fallback_idx = 0;
                        for (const auto& tc_val : d["tool_calls"]) {
                            if (!tc_val.is_object()) {
                                ++fallback_idx;
                                continue;
                            }
                            const int32_t idx = tc_val.contains("index")
                                ? static_cast<int32_t>(ReadInt64Any(tc_val, {"index"}))
                                : fallback_idx;
                            auto& acc = find_or_create_tool_acc(idx);
                            if (tc_val.contains("id") && tc_val["id"].is_string() &&
                                !tc_val["id"].get<std::string>().empty()) {
                                acc.id = tc_val["id"].get<std::string>();
                            }
                            if (tc_val.contains("function") && tc_val["function"].is_object()) {
                                const auto& fn = tc_val["function"];
                                if (fn.contains("name") && fn["name"].is_string() &&
                                    !fn["name"].get<std::string>().empty()) {
                                    acc.name = fn["name"].get<std::string>();
                                }
                                if (fn.contains("arguments") && fn["arguments"].is_string()) {
                                    acc.arguments.append(fn["arguments"].get<std::string>());
                                }
                            }
                            ++fallback_idx;
                        }
                    }
                } else if (first.contains("message") && first["message"].is_object()) {
                    const auto& msg = first["message"];
                    if (msg.contains("reasoning_content") && msg["reasoning_content"].is_string()) {
                        delta.reasoning_delta = msg["reasoning_content"].get<std::string>();
                    } else if (msg.contains("reasoning") && msg["reasoning"].is_string()) {
                        delta.reasoning_delta = msg["reasoning"].get<std::string>();
                    }
                    if (msg.contains("content")) raw_text = ExtractContentText(msg["content"]);
                } else if (first.contains("text") && first["text"].is_string()) {
                    raw_text = first["text"].get<std::string>();
                }
                if (!raw_text.empty()) {
                    if (delta.reasoning_delta.empty()) {
                        think_filter_.Feed(raw_text, delta.text_delta, delta.reasoning_delta);
                    } else {
                        delta.text_delta = std::move(raw_text);
                    }
                }
                if (delta.finish_reason == "tool_calls" || delta.finish_reason == "tool_use") {
                    FinalizeAccumulatedToolCalls(delta.tool_calls);
                }
            }
        } else {
            // Generic top-level text/delta fallback
            std::string raw_text;
            for (const char* k : {"delta", "content", "text", "reply"}) {
                if (root.contains(k) && root[k].is_string()) {
                    raw_text = root[k].get<std::string>();
                    break;
                }
            }
            if (!raw_text.empty()) {
                think_filter_.Feed(raw_text, delta.text_delta, delta.reasoning_delta);
            }
            if (root.contains("done") && root["done"].is_boolean() && root["done"].get<bool>()) {
                delta.is_done = true;
            }
        }
    }

    if (!delta.text_delta.empty() || !delta.reasoning_delta.empty() ||
        !delta.finish_reason.empty() || !delta.error_message.empty() ||
        !delta.tool_calls.empty() || !delta.thinking_blocks.empty() ||
        delta.usage.present || delta.is_done || delta.switched_to_responses) {
        out_deltas.push_back(std::move(delta));
    }
}

bool AiStreamSessionParser::ExtractNonStreamingJson(
    std::string_view raw_json,
    AiApiDialect /*dialect*/,
    AiStreamDelta& out_delta) {
    auto root = nlohmann::json::parse(raw_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return false;
    }
    if (const std::string err = ExtractJsonErrorText(root); !err.empty()) {
        out_delta.error_message = security::RedactLogText(err);
        return false;
    }
    out_delta.usage = ExtractUsage(root);
    out_delta.is_done = true;
    out_delta.used_json_fallback = true;

    std::string raw_text;
    if (root.contains("choices") && root["choices"].is_array() && !root["choices"].empty()) {
        const auto& first = root["choices"][0];
        if (first.contains("finish_reason") && first["finish_reason"].is_string()) {
            out_delta.finish_reason = first["finish_reason"].get<std::string>();
        }
        if (first.contains("message") && first["message"].is_object()) {
            const auto& msg = first["message"];
            if (msg.contains("reasoning_content") && msg["reasoning_content"].is_string()) {
                out_delta.reasoning_delta = msg["reasoning_content"].get<std::string>();
            } else if (msg.contains("reasoning") && msg["reasoning"].is_string()) {
                out_delta.reasoning_delta = msg["reasoning"].get<std::string>();
            }
            if (msg.contains("content")) raw_text = ExtractContentText(msg["content"]);
            if (msg.contains("tool_calls") && msg["tool_calls"].is_array()) {
                int32_t seq = 0;
                for (const auto& tc_val : msg["tool_calls"]) {
                    if (!tc_val.is_object() || !tc_val.contains("function")) continue;
                    const auto& fn = tc_val["function"];
                    if (!fn.is_object() || !fn.contains("name") || !fn["name"].is_string()) continue;
                    AiToolCall tc;
                    tc.id = (tc_val.contains("id") && tc_val["id"].is_string())
                        ? tc_val["id"].get<std::string>()
                        : ("call_" + std::to_string(++seq));
                    tc.name = fn["name"].get<std::string>();
                    tc.arguments_json = (fn.contains("arguments") && fn["arguments"].is_string())
                        ? fn["arguments"].get<std::string>()
                        : std::string("{}");
                    if (tc.arguments_json.empty()) tc.arguments_json = "{}";
                    out_delta.tool_calls.push_back(std::move(tc));
                }
            }
        } else if (first.contains("text") && first["text"].is_string()) {
            raw_text = first["text"].get<std::string>();
        }
    } else if (root.contains("output_text") || root.contains("output")) {
        if (root.contains("output_text") && root["output_text"].is_string()) {
            raw_text = root["output_text"].get<std::string>();
        }
        if (root.contains("output") && root["output"].is_array()) {
            int32_t seq = 0;
            for (const auto& item : root["output"]) {
                if (!item.is_object()) continue;
                const std::string t = (item.contains("type") && item["type"].is_string())
                    ? item["type"].get<std::string>()
                    : std::string();
                if (t == "function_call" && item.contains("name") && item["name"].is_string()) {
                    AiToolCall tc;
                    tc.id = (item.contains("call_id") && item["call_id"].is_string())
                        ? item["call_id"].get<std::string>()
                        : ((item.contains("id") && item["id"].is_string())
                               ? item["id"].get<std::string>()
                               : ("call_" + std::to_string(++seq)));
                    tc.name = item["name"].get<std::string>();
                    tc.arguments_json = (item.contains("arguments") && item["arguments"].is_string())
                        ? item["arguments"].get<std::string>()
                        : std::string("{}");
                    if (tc.arguments_json.empty()) tc.arguments_json = "{}";
                    out_delta.tool_calls.push_back(std::move(tc));
                } else if (t == "message" && item.contains("content") && item["content"].is_array()) {
                    raw_text.append(ExtractContentText(item["content"]));
                } else if (t == "reasoning" && item.contains("summary") && item["summary"].is_array()) {
                    out_delta.reasoning_delta.append(ExtractContentText(item["summary"]));
                }
            }
        }
    } else if (root.contains("content") && root["content"].is_array()) {
        if (root.contains("stop_reason") && root["stop_reason"].is_string()) {
            out_delta.finish_reason = root["stop_reason"].get<std::string>();
        }
        int32_t seq = 0;
        for (const auto& item : root["content"]) {
            if (!item.is_object() || !item.contains("type") || !item["type"].is_string()) continue;
            const std::string bt = item["type"].get<std::string>();
            if (bt == "text" && item.contains("text") && item["text"].is_string()) {
                raw_text.append(item["text"].get<std::string>());
            } else if (bt == "thinking") {
                AiThinkingBlock tb;
                tb.kind = "thinking";
                if (item.contains("thinking") && item["thinking"].is_string()) {
                    tb.text = item["thinking"].get<std::string>();
                    out_delta.reasoning_delta.append(tb.text);
                }
                if (item.contains("signature") && item["signature"].is_string()) {
                    tb.signature = item["signature"].get<std::string>();
                }
                out_delta.thinking_blocks.push_back(std::move(tb));
            } else if (bt == "redacted_thinking") {
                AiThinkingBlock tb;
                tb.kind = "redacted_thinking";
                if (item.contains("data") && item["data"].is_string()) {
                    tb.text = item["data"].get<std::string>();
                }
                out_delta.thinking_blocks.push_back(std::move(tb));
            } else if (bt == "tool_use" && item.contains("name") && item["name"].is_string()) {
                AiToolCall tc;
                tc.id = (item.contains("id") && item["id"].is_string())
                    ? item["id"].get<std::string>()
                    : ("call_" + std::to_string(++seq));
                tc.name = item["name"].get<std::string>();
                tc.arguments_json = item.contains("input") ? item["input"].dump() : std::string("{}");
                out_delta.tool_calls.push_back(std::move(tc));
            }
        }
    } else if (root.contains("candidates") && root["candidates"].is_array() && !root["candidates"].empty()) {
        const auto& c = root["candidates"][0];
        if (c.contains("finishReason") && c["finishReason"].is_string()) {
            out_delta.finish_reason = c["finishReason"].get<std::string>();
        }
        if (c.contains("content") && c["content"].is_object() &&
            c["content"].contains("parts") && c["content"]["parts"].is_array()) {
            int32_t seq = 0;
            for (const auto& part : c["content"]["parts"]) {
                if (!part.is_object()) continue;
                const bool is_thought = part.contains("thought") &&
                                        part["thought"].is_boolean() &&
                                        part["thought"].get<bool>();
                if (part.contains("text") && part["text"].is_string()) {
                    if (is_thought) out_delta.reasoning_delta.append(part["text"].get<std::string>());
                    else raw_text.append(part["text"].get<std::string>());
                }
                if (part.contains("functionCall") && part["functionCall"].is_object()) {
                    const auto& fc = part["functionCall"];
                    AiToolCall tc;
                    tc.id = (fc.contains("id") && fc["id"].is_string())
                        ? fc["id"].get<std::string>()
                        : ("call_" + std::to_string(++seq));
                    if (fc.contains("name") && fc["name"].is_string()) {
                        tc.name = fc["name"].get<std::string>();
                    }
                    tc.arguments_json = fc.contains("args") ? fc["args"].dump() : std::string("{}");
                    out_delta.tool_calls.push_back(std::move(tc));
                }
            }
        }
    } else {
        if (root.contains("message") && root["message"].is_object() &&
            root["message"].contains("content")) {
            raw_text = ExtractContentText(root["message"]["content"]);
        }
        if (raw_text.empty()) {
            for (const char* k : {"reply", "response", "content", "text"}) {
                if (root.contains(k) && root[k].is_string()) {
                    raw_text = root[k].get<std::string>();
                    break;
                }
            }
        }
    }

    if (out_delta.reasoning_delta.empty() && !raw_text.empty()) {
        ThinkTagStreamFilter filter;
        filter.Feed(raw_text, out_delta.text_delta, out_delta.reasoning_delta);
        filter.Flush(out_delta.text_delta, out_delta.reasoning_delta);
    } else {
        out_delta.text_delta = std::move(raw_text);
    }
    return true;
}

ModelCapabilities ClassifyModelCapabilities(
    std::string_view model_id,
    std::string_view base_url,
    std::string_view metadata_json) {
    ModelCapabilities caps;
    const std::string lower_id = ToLowerCopy(model_id);
    const std::string lower_url = ToLowerCopy(base_url);

    // Speech classification
    if (ContainsInsensitive(lower_id, "tts") || ContainsInsensitive(lower_id, "cosyvoice") ||
        ContainsInsensitive(lower_id, "sambert")) {
        caps.speech_class = SpeechModelClass::TtsOnly;
        caps.is_non_chat = true;
    } else if (ContainsInsensitive(lower_id, "realtime") || ContainsInsensitive(lower_id, "paraformer") ||
               ContainsInsensitive(lower_id, "fun-asr") || ContainsInsensitive(lower_id, "gummy") ||
               ContainsInsensitive(lower_id, "sauc")) {
        caps.speech_class = SpeechModelClass::RealtimeStream;
        caps.is_non_chat = true;
    } else if (ContainsInsensitive(lower_id, "whisper") || ContainsInsensitive(lower_id, "transcribe") ||
               ContainsInsensitive(lower_id, "sensevoice")) {
        caps.speech_class = ContainsInsensitive(lower_id, "gpt-4o-audio")
            ? SpeechModelClass::SyncChatInputAudio
            : SpeechModelClass::SyncMultipart;
        caps.is_non_chat = (caps.speech_class != SpeechModelClass::SyncChatInputAudio);
    } else if (ContainsInsensitive(lower_id, "embedding") || ContainsInsensitive(lower_id, "rerank") ||
               ContainsInsensitive(lower_id, "dall-e") || ContainsInsensitive(lower_id, "wanx") ||
               ContainsInsensitive(lower_id, "imagen") || ContainsInsensitive(lower_id, "ocr")) {
        caps.is_non_chat = true;
    }

    // Parse optional server metadata first
    if (!metadata_json.empty()) {
        auto meta = nlohmann::json::parse(metadata_json, nullptr, false);
        if (!meta.is_discarded() && meta.is_object()) {
            caps.from_server_metadata = true;
            for (const char* k : {"context_length", "context_window", "max_model_len", "inputTokenLimit"}) {
                if (const int64_t v = ReadInt64Any(meta, {k}); v > 0) {
                    caps.context_length_tokens = v;
                    break;
                }
            }
            if (caps.context_length_tokens == 0 &&
                meta.contains("limits") && meta["limits"].is_object()) {
                caps.context_length_tokens = ReadInt64Any(
                    meta["limits"], {"max_context_window_tokens", "context_length"});
            }
            if (meta.contains("reasoning") && meta["reasoning"].is_boolean()) {
                caps.supports_reasoning = meta["reasoning"].get<bool>();
            }
            if (meta.contains("thinking") && meta["thinking"].is_boolean()) {
                caps.supports_reasoning = caps.supports_reasoning || meta["thinking"].get<bool>();
            }
            if (meta.contains("vision") && meta["vision"].is_boolean()) {
                caps.supports_vision = meta["vision"].get<bool>();
            }
            if (meta.contains("multimodal") && meta["multimodal"].is_boolean()) {
                caps.supports_vision = caps.supports_vision || meta["multimodal"].get<bool>();
            }
            if (meta.contains("supported_reasoning_efforts") &&
                meta["supported_reasoning_efforts"].is_array()) {
                caps.supports_reasoning = true;
                for (const auto& e : meta["supported_reasoning_efforts"]) {
                    if (e.is_string()) caps.supported_efforts.push_back(ToLowerCopy(e.get<std::string>()));
                }
            }
            if (meta.contains("architecture") && meta["architecture"].is_object() &&
                meta["architecture"].contains("input_modalities") &&
                meta["architecture"]["input_modalities"].is_array()) {
                for (const auto& mod : meta["architecture"]["input_modalities"]) {
                    if (mod.is_string() && ToLowerCopy(mod.get<std::string>()) == "image") {
                        caps.supports_vision = true;
                    }
                }
            }
        }
    }

    // Rule heuristics when server metadata didn't explicitly set
    if (!caps.supports_reasoning) {
        if (ContainsInsensitive(lower_id, "o1") || ContainsInsensitive(lower_id, "o3") ||
            ContainsInsensitive(lower_id, "o4") || ContainsInsensitive(lower_id, "gpt-5") ||
            ContainsInsensitive(lower_id, "gpt-6") || ContainsInsensitive(lower_id, "r1") ||
            ContainsInsensitive(lower_id, "reasoner") || ContainsInsensitive(lower_id, "thinking") ||
            ContainsInsensitive(lower_id, "qwq") || ContainsInsensitive(lower_id, "qvq") ||
            ContainsInsensitive(lower_id, "qwen3") || ContainsInsensitive(lower_id, "claude-3-7") ||
            ContainsInsensitive(lower_id, "claude-4") || ContainsInsensitive(lower_id, "gemini-2.5") ||
            ContainsInsensitive(lower_id, "gemini-3") || ContainsInsensitive(lower_id, "gemini-4") ||
            ContainsInsensitive(lower_id, "grok-3")) {
            caps.supports_reasoning = true;
        }
    }
    if (!caps.supports_vision) {
        if (ContainsInsensitive(lower_id, "gpt-4o") || ContainsInsensitive(lower_id, "gpt-4.1") ||
            ContainsInsensitive(lower_id, "gpt-5") || ContainsInsensitive(lower_id, "gpt-6") ||
            ContainsInsensitive(lower_id, "claude-3") || ContainsInsensitive(lower_id, "claude-4") ||
            ContainsInsensitive(lower_id, "gemini") || ContainsInsensitive(lower_id, "-vl") ||
            ContainsInsensitive(lower_id, "vision") || ContainsInsensitive(lower_id, "qvq") ||
            ContainsInsensitive(lower_url, "generativelanguage.googleapis.com")) {
            caps.supports_vision = true;
        }
    }
    if (caps.supports_reasoning && caps.supported_efforts.empty()) {
        caps.supported_efforts = {"low", "medium", "high"};
        if (ContainsInsensitive(lower_id, "gemini-3") ||
            ContainsInsensitive(lower_id, "gemini-4") ||
            ContainsInsensitive(lower_id, "gpt-5")) {
            caps.supported_efforts.push_back("xhigh");
        }
    }
    return caps;
}

BuiltChatRequest BuildChatRequestJson(std::string_view canonical_request_json) {
    BuiltChatRequest res;
    auto req = nlohmann::json::parse(canonical_request_json, nullptr, false);
    if (req.is_discarded() || !req.is_object()) {
        res.error_message = "Invalid request spec JSON.";
        return res;
    }

    const int32_t d_int = static_cast<int32_t>(ReadInt64Any(req, {"dialect"}));
    const AiApiDialect dialect = (d_int >= 0 && d_int <= 4)
        ? static_cast<AiApiDialect>(d_int)
        : AiApiDialect::OpenAiChatSse;
    res.dialect = dialect;

    const std::string base_url = (req.contains("baseUrl") && req["baseUrl"].is_string())
        ? req["baseUrl"].get<std::string>()
        : std::string();
    const std::string api_key = (req.contains("apiKey") && req["apiKey"].is_string())
        ? req["apiKey"].get<std::string>()
        : std::string();
    const std::string model = (req.contains("model") && req["model"].is_string())
        ? req["model"].get<std::string>()
        : std::string();
    const bool stream = !req.contains("stream") || !req["stream"].is_boolean() || req["stream"].get<bool>();
    const std::string sys_prompt = (req.contains("systemPrompt") && req["systemPrompt"].is_string())
        ? req["systemPrompt"].get<std::string>()
        : std::string();
    const std::string effort = (req.contains("reasoningEffort") && req["reasoningEffort"].is_string())
        ? ToLowerCopy(req["reasoningEffort"].get<std::string>())
        : std::string();
    const double temperature = (req.contains("temperature") && req["temperature"].is_number())
        ? req["temperature"].get<double>()
        : 0.3;

    const nlohmann::json msgs = (req.contains("messages") && req["messages"].is_array())
        ? req["messages"]
        : nlohmann::json::array();
    const nlohmann::json tools = (req.contains("tools") && req["tools"].is_array())
        ? req["tools"]
        : nlohmann::json::array();

    std::string trimmed_base = base_url;
    while (!trimmed_base.empty() && trimmed_base.back() == '/') trimmed_base.pop_back();

    res.headers.push_back({"Content-Type", "application/json"});

    if (dialect == AiApiDialect::AnthropicMessagesSse) {
        res.url = trimmed_base + "/v1/messages";
        res.headers.push_back({"anthropic-version", "2023-06-01"});
        if (!api_key.empty()) res.headers.push_back({"x-api-key", api_key});

        nlohmann::json body = nlohmann::json::object();
        body["model"] = model;
        body["stream"] = stream;
        if (!sys_prompt.empty()) body["system"] = sys_prompt;

        int32_t budget = 0;
        int32_t max_tokens = ContainsInsensitive(model, "claude-3-") ? 4096 : 8192;
        if (effort == "low") { budget = 2048; max_tokens = 8192; }
        else if (effort == "medium") { budget = 4096; max_tokens = 12288; }
        else if (effort == "high") { budget = 8192; max_tokens = 16384; }
        else if (effort == "xhigh" || effort == "extra") { budget = 16384; max_tokens = 24576; }
        body["max_tokens"] = max_tokens;
        if (budget > 0) {
            body["thinking"] = nlohmann::json{{"type", "enabled"}, {"budget_tokens", budget}};
        } else {
            body["temperature"] = std::clamp(temperature, 0.0, 1.0);
        }

        // Convert and collapse adjacent same-role messages, trimming leading non-user messages.
        nlohmann::json ant_msgs = nlohmann::json::array();
        for (const auto& m : msgs) {
            if (!m.is_object()) continue;
            const std::string role = (m.contains("role") && m["role"].is_string())
                ? m["role"].get<std::string>()
                : std::string("user");
            if (role == "system") continue;
            const std::string target_role = (role == "assistant") ? "assistant" : "user";
            nlohmann::json item = nlohmann::json::object();
            item["role"] = target_role;
            item["content"] = m.contains("content") ? m["content"] : nlohmann::json("");
            if (ant_msgs.empty() && target_role != "user") continue;
            if (!ant_msgs.empty() && ant_msgs.back()["role"] == target_role &&
                ant_msgs.back()["content"].is_string() && item["content"].is_string()) {
                ant_msgs.back()["content"] = ant_msgs.back()["content"].get<std::string>() +
                    "\n" + item["content"].get<std::string>();
            } else {
                ant_msgs.push_back(std::move(item));
            }
        }
        body["messages"] = std::move(ant_msgs);
        if (!tools.empty()) {
            nlohmann::json ant_tools = nlohmann::json::array();
            for (const auto& t : tools) {
                if (!t.is_object() || !t.contains("function")) continue;
                const auto& fn = t["function"];
                ant_tools.push_back(nlohmann::json{
                    {"name", fn.value("name", "")},
                    {"description", fn.value("description", "")},
                    {"input_schema", fn.value("parameters", nlohmann::json::object())},
                });
            }
            if (!ant_tools.empty()) {
                body["tools"] = std::move(ant_tools);
                body["tool_choice"] = nlohmann::json{{"type", "auto"}};
            }
        }
        res.body_json = body.dump();
        res.ok = true;
        return res;
    }

    if (dialect == AiApiDialect::GeminiGenerateContentSse) {
        const std::string action = stream ? ":streamGenerateContent?alt=sse" : ":generateContent";
        res.url = trimmed_base + "/models/" + model + action;
        if (!api_key.empty()) res.headers.push_back({"x-goog-api-key", api_key});

        nlohmann::json body = nlohmann::json::object();
        if (!sys_prompt.empty()) {
            body["systemInstruction"] = nlohmann::json{
                {"parts", nlohmann::json::array({nlohmann::json{{"text", sys_prompt}}})},
            };
        }
        nlohmann::json gen_cfg = nlohmann::json::object();
        if (!ContainsInsensitive(model, "gemini-4")) {
            gen_cfg["temperature"] = temperature;
        }
        if (!effort.empty()) {
            nlohmann::json tcfg = nlohmann::json{{"includeThoughts", true}};
            if (ContainsInsensitive(model, "gemini-3") || ContainsInsensitive(model, "gemini-4")) {
                tcfg["thinkingLevel"] = (effort == "xhigh" || effort == "extra")
                    ? "XHIGH"
                    : ToUpperCopy(effort);
            } else {
                int32_t tb = 2048;
                if (effort == "medium") tb = 6144;
                else if (effort == "high") tb = 16384;
                else if (effort == "xhigh" || effort == "extra") tb = 24576;
                tcfg["thinkingBudget"] = tb;
            }
            gen_cfg["thinkingConfig"] = std::move(tcfg);
        }
        body["generationConfig"] = std::move(gen_cfg);

        nlohmann::json contents = nlohmann::json::array();
        for (const auto& m : msgs) {
            if (!m.is_object()) continue;
            const std::string role = m.value("role", "user");
            if (role == "system") continue;
            const std::string g_role = (role == "assistant") ? "model" : "user";
            const std::string text = ExtractContentText(m.value("content", nlohmann::json("")));
            nlohmann::json part = nlohmann::json{{"text", text}};
            if (!contents.empty() && contents.back()["role"] == g_role) {
                contents.back()["parts"].push_back(std::move(part));
            } else {
                contents.push_back(nlohmann::json{
                    {"role", g_role},
                    {"parts", nlohmann::json::array({std::move(part)})},
                });
            }
        }
        body["contents"] = std::move(contents);
        if (!tools.empty()) {
            nlohmann::json decls = nlohmann::json::array();
            for (const auto& t : tools) {
                if (!t.is_object() || !t.contains("function")) continue;
                const auto& fn = t["function"];
                nlohmann::json decl = nlohmann::json{
                    {"name", fn.value("name", "")},
                    {"description", fn.value("description", "")},
                };
                if (fn.contains("parameters") && fn["parameters"].is_object()) {
                    nlohmann::json sanitized = SanitizeGeminiSchema(fn["parameters"]);
                    if (sanitized.contains("properties") &&
                        sanitized["properties"].is_object() &&
                        !sanitized["properties"].empty()) {
                        decl["parameters"] = std::move(sanitized);
                    }
                }
                decls.push_back(std::move(decl));
            }
            if (!decls.empty()) {
                body["tools"] = nlohmann::json::array({nlohmann::json{{"functionDeclarations", std::move(decls)}}});
                body["toolConfig"] = nlohmann::json{
                    {"functionCallingConfig", nlohmann::json{{"mode", "AUTO"}}},
                };
            }
        }
        res.body_json = body.dump();
        res.ok = true;
        return res;
    }

    if (dialect == AiApiDialect::OpenAiResponsesSse) {
        res.url = trimmed_base + "/responses";
        if (!api_key.empty()) res.headers.push_back({"Authorization", "Bearer " + api_key});
        nlohmann::json body = nlohmann::json::object();
        body["model"] = model;
        body["stream"] = stream;
        if (!sys_prompt.empty()) body["instructions"] = sys_prompt;
        if (!effort.empty()) body["reasoning"] = nlohmann::json{{"effort", effort}};
        nlohmann::json input = nlohmann::json::array();
        for (const auto& m : msgs) {
            if (!m.is_object()) continue;
            const std::string role = m.value("role", "user");
            if (role == "system") continue;
            input.push_back(nlohmann::json{
                {"type", "message"},
                {"role", role},
                {"content", nlohmann::json::array({
                    nlohmann::json{{"type", "input_text"}, {"text", ExtractContentText(m.value("content", nlohmann::json("")))}}
                })},
            });
        }
        body["input"] = std::move(input);
        if (!tools.empty()) {
            nlohmann::json flat_tools = nlohmann::json::array();
            for (const auto& t : tools) {
                if (!t.is_object() || !t.contains("function")) continue;
                const auto& fn = t["function"];
                flat_tools.push_back(nlohmann::json{
                    {"type", "function"},
                    {"name", fn.value("name", "")},
                    {"description", fn.value("description", "")},
                    {"parameters", fn.value("parameters", nlohmann::json::object())},
                });
            }
            if (!flat_tools.empty()) {
                body["tools"] = std::move(flat_tools);
                body["tool_choice"] = "auto";
            }
        }
        res.body_json = body.dump();
        res.ok = true;
        return res;
    }

    // Default OpenAI Chat Completions SSE
    res.url = trimmed_base + "/chat/completions";
    if (!api_key.empty()) res.headers.push_back({"Authorization", "Bearer " + api_key});
    nlohmann::json body = nlohmann::json::object();
    body["model"] = model;
    body["stream"] = stream;
    body["temperature"] = temperature;
    if (!effort.empty()) body["reasoning_effort"] = effort;

    nlohmann::json out_msgs = nlohmann::json::array();
    if (!sys_prompt.empty()) {
        out_msgs.push_back(nlohmann::json{{"role", "system"}, {"content", sys_prompt}});
    }
    for (const auto& m : msgs) {
        if (m.is_object()) out_msgs.push_back(m);
    }
    body["messages"] = std::move(out_msgs);
    if (!tools.empty()) {
        body["tools"] = tools;
        body["tool_choice"] = "auto";
    }
    res.body_json = body.dump();
    res.ok = true;
    return res;
}

} // namespace cohavora::agent_core
