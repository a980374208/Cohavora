// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/openai_stream_parser.h"

#include "src/core/security/safe_log_redactor.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <unordered_map>

namespace cohavora::agent_core {
namespace {

std::string SafeJsonDump(const nlohmann::json& j) {
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

const nlohmann::json* FindField(const nlohmann::json& obj, const char* key) noexcept {
    if (!obj.is_object() || !key) return nullptr;
    const auto it = obj.find(key);
    return (it != obj.end()) ? &(*it) : nullptr;
}

const nlohmann::json* AtIndex(const nlohmann::json& arr, size_t idx) noexcept {
    if (!arr.is_array() || idx >= arr.size()) return nullptr;
    return &(arr[idx]);
}

std::string GetStringOrEmpty(const nlohmann::json& obj, const char* key) {
    const auto* f = FindField(obj, key);
    return (f && f->is_string()) ? f->get<std::string>() : std::string();
}

bool GetBoolOrDefault(const nlohmann::json& obj, const char* key, bool def_val) noexcept {
    const auto* f = FindField(obj, key);
    return (f && f->is_boolean()) ? f->get<bool>() : def_val;
}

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

bool StartsWithInsensitive(std::string_view s, std::string_view prefix) noexcept {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (ToLowerChar(static_cast<unsigned char>(s[i])) !=
            ToLowerChar(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

bool EndsWithInsensitive(std::string_view s, std::string_view suffix) noexcept {
    if (s.size() < suffix.size()) return false;
    const size_t off = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (ToLowerChar(static_cast<unsigned char>(s[off + i])) !=
            ToLowerChar(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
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
        const std::string ptype = GetStringOrEmpty(item, "type");
        if (ptype == "thinking" || ptype == "redacted_thinking" ||
            ptype == "tool_use" || ptype == "tool_result" ||
            ptype == "image" || ptype == "image_url" || ptype == "input_image") {
            continue;
        }
        if (const auto* t = FindField(item, "text"); t && t->is_string()) {
            combined.append(t->get<std::string>());
        } else if (const auto* c = FindField(item, "content"); c && c->is_string()) {
            combined.append(c->get<std::string>());
        }
    }
    return combined;
}

std::string ExtractJsonErrorText(const nlohmann::json& root) {
    if (!root.is_object()) return {};
    if (const auto* err = FindField(root, "error"); err && !err->is_null()) {
        if (err->is_string()) return err->get<std::string>();
        if (err->is_object()) {
            for (const char* k : {"message", "detail", "code"}) {
                const std::string v = GetStringOrEmpty(*err, k);
                if (!v.empty()) return v;
            }
        }
    }
    for (const char* k : {"message", "detail"}) {
        const std::string v = GetStringOrEmpty(root, k);
        if (!v.empty()) return v;
    }
    return {};
}

int64_t ReadInt64Any(const nlohmann::json& obj, std::initializer_list<const char*> keys) noexcept {
    if (!obj.is_object()) return 0;
    for (const char* k : keys) {
        const auto* v = FindField(obj, k);
        if (!v) continue;
        if (v->is_number_unsigned()) {
            const uint64_t u = v->get<uint64_t>();
            constexpr uint64_t kMax = static_cast<uint64_t>((std::numeric_limits<int64_t>::max)());
            return (u > kMax) ? (std::numeric_limits<int64_t>::max)() : static_cast<int64_t>(u);
        }
        if (v->is_number_integer()) {
            return v->get<int64_t>();
        }
    }
    return 0;
}

AiTokenUsage ExtractUsage(const nlohmann::json& root) {
    AiTokenUsage u;
    if (!root.is_object()) return u;
    if (const auto* j = FindField(root, "usage"); j && j->is_object()) {
        u.present = true;
        u.input_tokens = ReadInt64Any(*j, {"prompt_tokens", "input_tokens"});
        u.output_tokens = ReadInt64Any(*j, {"completion_tokens", "output_tokens"});
        u.total_tokens = ReadInt64Any(*j, {"total_tokens"});
        if (const auto* ctd = FindField(*j, "completion_tokens_details"); ctd && ctd->is_object()) {
            u.reasoning_tokens = ReadInt64Any(*ctd, {"reasoning_tokens"});
        } else if (const auto* otd = FindField(*j, "output_tokens_details"); otd && otd->is_object()) {
            u.reasoning_tokens = ReadInt64Any(*otd, {"reasoning_tokens"});
        }
        if (u.total_tokens == 0) u.total_tokens = u.input_tokens + u.output_tokens;
        return u;
    }
    if (const auto* j = FindField(root, "usageMetadata"); j && j->is_object()) {
        u.present = true;
        u.input_tokens = ReadInt64Any(*j, {"promptTokenCount"});
        u.output_tokens = ReadInt64Any(*j, {"candidatesTokenCount"});
        u.total_tokens = ReadInt64Any(*j, {"totalTokenCount"});
        u.reasoning_tokens = ReadInt64Any(*j, {"thoughtsTokenCount"});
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

nlohmann::json SanitizeGeminiSchema(const nlohmann::json& schema, bool is_root = true) {
    if (schema.is_array()) {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& item : schema) arr.push_back(SanitizeGeminiSchema(item, false));
        return arr;
    }
    if (!schema.is_object()) return schema;
    nlohmann::json out = nlohmann::json::object();
    std::string upper_type;
    for (auto it = schema.begin(); it != schema.end(); ++it) {
        const std::string& k = it.key();
        if (k == "additionalProperties" || k == "$schema" || k == "$id" || k == "default") {
            continue;
        }
        if (k == "type" && it.value().is_string()) {
            upper_type = ToUpperCopy(TrimAscii(it.value().get<std::string>()));
            out[k] = upper_type;
        } else if (k == "properties" && it.value().is_object()) {
            nlohmann::json clean_props = nlohmann::json::object();
            for (auto pit = it.value().begin(); pit != it.value().end(); ++pit) {
                clean_props[pit.key()] = pit.value().is_object()
                    ? SanitizeGeminiSchema(pit.value(), false)
                    : pit.value();
            }
            out[k] = std::move(clean_props);
        } else {
            out[k] = SanitizeGeminiSchema(it.value(), false);
        }
    }
    if (is_root && upper_type == "OBJECT") {
        const auto* props = FindField(out, "properties");
        if (!props || !props->is_object() || props->empty()) {
            return nlohmann::json::object();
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

    const std::string root_type = GetStringOrEmpty(root, "type");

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
        const auto* delta_field = FindField(root, "delta");
        if (ev_type == "response.output_text.delta" &&
            delta_field && delta_field->is_string()) {
            think_filter_.Feed(delta_field->get<std::string>(), delta.text_delta, delta.reasoning_delta);
        } else if ((ev_type == "response.reasoning_summary_text.delta" ||
                    ev_type == "response.reasoning_text.delta" ||
                    ev_type == "response.reasoning.delta") &&
                   delta_field && delta_field->is_string()) {
            delta.reasoning_delta = delta_field->get<std::string>();
        } else if (ev_type == "response.output_item.added") {
            if (const auto* item = FindField(root, "item"); item && item->is_object()) {
                if (GetStringOrEmpty(*item, "type") == "function_call") {
                    const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
                    auto& acc = find_or_create_tool_acc(idx);
                    const std::string call_id = GetStringOrEmpty(*item, "call_id");
                    if (!call_id.empty()) {
                        acc.id = call_id;
                    } else {
                        const std::string item_id = GetStringOrEmpty(*item, "id");
                        if (!item_id.empty()) acc.id = item_id;
                    }
                    const std::string fn_name = GetStringOrEmpty(*item, "name");
                    if (!fn_name.empty()) {
                        acc.name = fn_name;
                    }
                }
            }
        } else if (ev_type == "response.function_call_arguments.delta" &&
                   delta_field && delta_field->is_string()) {
            const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
            auto& acc = find_or_create_tool_acc(idx);
            acc.arguments.append(delta_field->get<std::string>());
            acc.has_delta = true;
        } else if (ev_type == "response.function_call_arguments.done") {
            if (const auto* args_f = FindField(root, "arguments"); args_f && args_f->is_string()) {
                const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"output_index"}));
                auto& acc = find_or_create_tool_acc(idx);
                acc.arguments = args_f->get<std::string>();
                acc.has_delta = true;
            }
        } else if (ev_type == "response.completed" || ev_type == "response.done") {
            if (const auto* resp = FindField(root, "response"); resp && resp->is_object()) {
                if (const auto ru = ExtractUsage(*resp); ru.present) {
                    delta.usage = ru;
                    latest_usage_ = ru;
                }
                const auto* out_arr = FindField(*resp, "output");
                if (out_arr && out_arr->is_array() && tool_acc_.empty()) {
                    int32_t idx = 0;
                    for (const auto& item : *out_arr) {
                        if (item.is_object() && GetStringOrEmpty(item, "type") == "function_call") {
                            auto& acc = find_or_create_tool_acc(idx);
                            const std::string call_id = GetStringOrEmpty(item, "call_id");
                            if (!call_id.empty()) {
                                acc.id = call_id;
                            } else {
                                const std::string item_id = GetStringOrEmpty(item, "id");
                                if (!item_id.empty()) acc.id = item_id;
                            }
                            const std::string fn_name = GetStringOrEmpty(item, "name");
                            if (!fn_name.empty()) acc.name = fn_name;
                            if (const auto* af = FindField(item, "arguments"); af && af->is_string()) {
                                acc.arguments = af->get<std::string>();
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
        if (ev_type == "content_block_start") {
            if (const auto* cb = FindField(root, "content_block"); cb && cb->is_object()) {
                const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"index"}));
                const std::string ctype = GetStringOrEmpty(*cb, "type");
                if (ctype == "tool_use") {
                    auto& acc = find_or_create_tool_acc(idx);
                    const std::string cb_id = GetStringOrEmpty(*cb, "id");
                    if (!cb_id.empty()) acc.id = cb_id;
                    const std::string cb_name = GetStringOrEmpty(*cb, "name");
                    if (!cb_name.empty()) acc.name = cb_name;
                    if (const auto* inp = FindField(*cb, "input"); inp && inp->is_object()) {
                        acc.arguments = SafeJsonDump(*inp);
                    }
                } else if (ctype == "thinking" || ctype == "redacted_thinking") {
                    AnthropicBlockAcc b;
                    b.index = idx;
                    b.type = ctype;
                    if (const auto* th = FindField(*cb, "thinking"); th && th->is_string()) {
                        b.thinking_text = th->get<std::string>();
                        delta.reasoning_delta = b.thinking_text;
                    }
                    b.signature = GetStringOrEmpty(*cb, "signature");
                    b.redacted_data = GetStringOrEmpty(*cb, "data");
                    block_acc_.push_back(std::move(b));
                }
            }
        } else if (ev_type == "content_block_delta") {
            if (const auto* d = FindField(root, "delta"); d && d->is_object()) {
                const int32_t idx = static_cast<int32_t>(ReadInt64Any(root, {"index"}));
                const std::string dtype = GetStringOrEmpty(*d, "type");
                if (dtype == "text_delta") {
                    if (const auto* tf = FindField(*d, "text"); tf && tf->is_string()) {
                        think_filter_.Feed(tf->get<std::string>(), delta.text_delta, delta.reasoning_delta);
                    }
                } else if (dtype == "thinking_delta") {
                    if (const auto* th = FindField(*d, "thinking"); th && th->is_string()) {
                        const std::string piece = th->get<std::string>();
                        delta.reasoning_delta = piece;
                        for (auto& b : block_acc_) {
                            if (b.index == idx) b.thinking_text.append(piece);
                        }
                    }
                } else if (dtype == "signature_delta") {
                    if (const auto* sf = FindField(*d, "signature"); sf && sf->is_string()) {
                        const std::string sig = sf->get<std::string>();
                        for (auto& b : block_acc_) {
                            if (b.index == idx) b.signature.append(sig);
                        }
                    }
                } else if (dtype == "input_json_delta") {
                    if (const auto* pj = FindField(*d, "partial_json"); pj && pj->is_string()) {
                        auto& acc = find_or_create_tool_acc(idx);
                        if (!acc.has_delta) {
                            acc.arguments.clear();
                            acc.has_delta = true;
                        }
                        acc.arguments.append(pj->get<std::string>());
                    }
                }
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
        } else if (ev_type == "message_delta") {
            if (const auto* d = FindField(root, "delta"); d && d->is_object()) {
                const std::string sr = GetStringOrEmpty(*d, "stop_reason");
                if (!sr.empty()) {
                    delta.finish_reason = sr;
                    latest_finish_reason_ = delta.finish_reason;
                }
            }
        } else if (ev_type == "message_stop") {
            think_filter_.Flush(delta.text_delta, delta.reasoning_delta);
            delta.is_done = true;
            delta.finish_reason = latest_finish_reason_;
            FinalizeAccumulatedToolCalls(delta.tool_calls);
            delta.thinking_blocks = final_thinking_blocks_;
        }
    } else if (dialect_ == AiApiDialect::GeminiGenerateContentSse) {
        if (const auto* cands = FindField(root, "candidates"); cands && cands->is_array()) {
            if (const auto* c = AtIndex(*cands, 0); c && c->is_object()) {
                const std::string fr = GetStringOrEmpty(*c, "finishReason");
                if (!fr.empty()) {
                    delta.finish_reason = fr;
                    latest_finish_reason_ = delta.finish_reason;
                }
                const auto* content_obj = FindField(*c, "content");
                const auto* parts_arr = content_obj ? FindField(*content_obj, "parts") : nullptr;
                if (parts_arr && parts_arr->is_array()) {
                    std::string raw_text;
                    for (const auto& part : *parts_arr) {
                        if (!part.is_object()) continue;
                        const bool is_thought = GetBoolOrDefault(part, "thought", false);
                        if (const auto* tf = FindField(part, "text"); tf && tf->is_string()) {
                            const std::string t = tf->get<std::string>();
                            if (is_thought) {
                                delta.reasoning_delta.append(t);
                            } else {
                                raw_text.append(t);
                            }
                        }
                        if (const auto* sig_f = FindField(part, "thoughtSignature");
                            sig_f && sig_f->is_string()) {
                            AiThinkingBlock tb;
                            tb.kind = "gemini_thought";
                            tb.signature = sig_f->get<std::string>();
                            final_thinking_blocks_.push_back(tb);
                            delta.thinking_blocks.push_back(std::move(tb));
                        }
                        if (const auto* fc = FindField(part, "functionCall"); fc && fc->is_object()) {
                            const int32_t next_idx = static_cast<int32_t>(tool_acc_.size());
                            auto& acc = find_or_create_tool_acc(next_idx);
                            const std::string fc_id = GetStringOrEmpty(*fc, "id");
                            if (!fc_id.empty()) {
                                acc.id = fc_id;
                                acc.provider_call_id = fc_id;
                            }
                            const std::string fc_name = GetStringOrEmpty(*fc, "name");
                            if (!fc_name.empty()) {
                                acc.name = fc_name;
                            }
                            if (const auto* args_f = FindField(*fc, "args")) {
                                acc.arguments = SafeJsonDump(*args_f);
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
            const auto* pf = FindField(root, "promptFeedback");
            const std::string block_reason = pf ? GetStringOrEmpty(*pf, "blockReason") : std::string();
            if (!block_reason.empty()) {
                delta.error_message = "Gemini blocked prompt: " + block_reason;
            } else if (IsGeminiBlockFinishReason(delta.finish_reason)) {
                delta.error_message = "Gemini stopped due to " + delta.finish_reason;
            }
        }
    } else {
        // OpenAI Chat Completions SSE
        const auto* choices = FindField(root, "choices");
        if (choices && choices->is_array() && !choices->empty()) {
            if (const auto* first = AtIndex(*choices, 0); first && first->is_object()) {
                const std::string fr = GetStringOrEmpty(*first, "finish_reason");
                if (!fr.empty()) {
                    delta.finish_reason = fr;
                    latest_finish_reason_ = delta.finish_reason;
                }
                std::string raw_text;
                if (const auto* d = FindField(*first, "delta"); d && d->is_object()) {
                    if (const auto* rc = FindField(*d, "reasoning_content"); rc && rc->is_string()) {
                        delta.reasoning_delta = rc->get<std::string>();
                    } else if (const auto* r = FindField(*d, "reasoning"); r && r->is_string()) {
                        delta.reasoning_delta = r->get<std::string>();
                    }
                    if (const auto* cf = FindField(*d, "content")) {
                        raw_text = ExtractContentText(*cf);
                    }
                    if (raw_text.empty()) {
                        raw_text = GetStringOrEmpty(*d, "text");
                    }
                    if (const auto* tcs = FindField(*d, "tool_calls"); tcs && tcs->is_array()) {
                        int32_t fallback_idx = 0;
                        for (const auto& tc_val : *tcs) {
                            if (!tc_val.is_object()) {
                                ++fallback_idx;
                                continue;
                            }
                            const int32_t idx = FindField(tc_val, "index")
                                ? static_cast<int32_t>(ReadInt64Any(tc_val, {"index"}))
                                : fallback_idx;
                            auto& acc = find_or_create_tool_acc(idx);
                            const std::string tc_id = GetStringOrEmpty(tc_val, "id");
                            if (!tc_id.empty()) {
                                acc.id = tc_id;
                            }
                            if (const auto* fn = FindField(tc_val, "function"); fn && fn->is_object()) {
                                const std::string fn_name = GetStringOrEmpty(*fn, "name");
                                if (!fn_name.empty()) {
                                    acc.name = fn_name;
                                }
                                if (const auto* af = FindField(*fn, "arguments"); af && af->is_string()) {
                                    acc.arguments.append(af->get<std::string>());
                                }
                            }
                            ++fallback_idx;
                        }
                    }
                } else if (const auto* msg = FindField(*first, "message"); msg && msg->is_object()) {
                    if (const auto* rc = FindField(*msg, "reasoning_content"); rc && rc->is_string()) {
                        delta.reasoning_delta = rc->get<std::string>();
                    } else if (const auto* r = FindField(*msg, "reasoning"); r && r->is_string()) {
                        delta.reasoning_delta = r->get<std::string>();
                    }
                    if (const auto* cf = FindField(*msg, "content")) {
                        raw_text = ExtractContentText(*cf);
                    }
                } else {
                    raw_text = GetStringOrEmpty(*first, "text");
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
                if (const auto* f = FindField(root, k); f && f->is_string()) {
                    raw_text = f->get<std::string>();
                    break;
                }
            }
            if (!raw_text.empty()) {
                think_filter_.Feed(raw_text, delta.text_delta, delta.reasoning_delta);
            }
            if (GetBoolOrDefault(root, "done", false)) {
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
    const auto* choices = FindField(root, "choices");
    const auto* output_text_f = FindField(root, "output_text");
    const auto* output_f = FindField(root, "output");
    const auto* content_f = FindField(root, "content");
    const auto* cands_f = FindField(root, "candidates");
    if (choices && choices->is_array() && !choices->empty()) {
        if (const auto* first = AtIndex(*choices, 0); first && first->is_object()) {
            out_delta.finish_reason = GetStringOrEmpty(*first, "finish_reason");
            if (const auto* msg = FindField(*first, "message"); msg && msg->is_object()) {
                if (const auto* rc = FindField(*msg, "reasoning_content"); rc && rc->is_string()) {
                    out_delta.reasoning_delta = rc->get<std::string>();
                } else if (const auto* r = FindField(*msg, "reasoning"); r && r->is_string()) {
                    out_delta.reasoning_delta = r->get<std::string>();
                }
                if (const auto* cf = FindField(*msg, "content")) {
                    raw_text = ExtractContentText(*cf);
                }
                if (const auto* tcs = FindField(*msg, "tool_calls"); tcs && tcs->is_array()) {
                    int32_t seq = 0;
                    for (const auto& tc_val : *tcs) {
                        if (!tc_val.is_object()) continue;
                        const auto* fn = FindField(tc_val, "function");
                        if (!fn || !fn->is_object()) continue;
                        const std::string fn_name = GetStringOrEmpty(*fn, "name");
                        if (fn_name.empty()) continue;
                        AiToolCall tc;
                        const std::string tc_id = GetStringOrEmpty(tc_val, "id");
                        tc.id = !tc_id.empty() ? tc_id : ("call_" + std::to_string(++seq));
                        tc.name = fn_name;
                        tc.arguments_json = GetStringOrEmpty(*fn, "arguments");
                        if (tc.arguments_json.empty()) tc.arguments_json = "{}";
                        out_delta.tool_calls.push_back(std::move(tc));
                    }
                }
            } else {
                raw_text = GetStringOrEmpty(*first, "text");
            }
        }
    } else if (output_text_f || output_f) {
        if (output_text_f && output_text_f->is_string()) {
            raw_text = output_text_f->get<std::string>();
        }
        if (output_f && output_f->is_array()) {
            int32_t seq = 0;
            for (const auto& item : *output_f) {
                if (!item.is_object()) continue;
                const std::string t = GetStringOrEmpty(item, "type");
                const std::string item_name = GetStringOrEmpty(item, "name");
                if (t == "function_call" && !item_name.empty()) {
                    AiToolCall tc;
                    const std::string cid = GetStringOrEmpty(item, "call_id");
                    const std::string iid = GetStringOrEmpty(item, "id");
                    tc.id = !cid.empty() ? cid : (!iid.empty() ? iid : ("call_" + std::to_string(++seq)));
                    tc.name = item_name;
                    tc.arguments_json = GetStringOrEmpty(item, "arguments");
                    if (tc.arguments_json.empty()) tc.arguments_json = "{}";
                    out_delta.tool_calls.push_back(std::move(tc));
                } else if (t == "message") {
                    if (const auto* cf = FindField(item, "content"); cf && cf->is_array()) {
                        raw_text.append(ExtractContentText(*cf));
                    }
                } else if (t == "reasoning") {
                    if (const auto* sf = FindField(item, "summary"); sf && sf->is_array()) {
                        out_delta.reasoning_delta.append(ExtractContentText(*sf));
                    }
                }
            }
        }
    } else if (content_f && content_f->is_array()) {
        out_delta.finish_reason = GetStringOrEmpty(root, "stop_reason");
        int32_t seq = 0;
        for (const auto& item : *content_f) {
            if (!item.is_object()) continue;
            const std::string bt = GetStringOrEmpty(item, "type");
            if (bt.empty()) continue;
            if (bt == "text") {
                raw_text.append(GetStringOrEmpty(item, "text"));
            } else if (bt == "thinking") {
                AiThinkingBlock tb;
                tb.kind = "thinking";
                tb.text = GetStringOrEmpty(item, "thinking");
                out_delta.reasoning_delta.append(tb.text);
                tb.signature = GetStringOrEmpty(item, "signature");
                out_delta.thinking_blocks.push_back(std::move(tb));
            } else if (bt == "redacted_thinking") {
                AiThinkingBlock tb;
                tb.kind = "redacted_thinking";
                tb.text = GetStringOrEmpty(item, "data");
                out_delta.thinking_blocks.push_back(std::move(tb));
            } else if (bt == "tool_use") {
                const std::string tname = GetStringOrEmpty(item, "name");
                if (!tname.empty()) {
                    AiToolCall tc;
                    const std::string tid = GetStringOrEmpty(item, "id");
                    tc.id = !tid.empty() ? tid : ("call_" + std::to_string(++seq));
                    tc.name = tname;
                    if (const auto* inp = FindField(item, "input")) {
                        tc.arguments_json = SafeJsonDump(*inp);
                    } else {
                        tc.arguments_json = "{}";
                    }
                    out_delta.tool_calls.push_back(std::move(tc));
                }
            }
        }
    } else if (cands_f && cands_f->is_array() && !cands_f->empty()) {
        if (const auto* c = AtIndex(*cands_f, 0); c && c->is_object()) {
            out_delta.finish_reason = GetStringOrEmpty(*c, "finishReason");
            const auto* c_content = FindField(*c, "content");
            const auto* parts_arr = c_content ? FindField(*c_content, "parts") : nullptr;
            if (parts_arr && parts_arr->is_array()) {
                int32_t seq = 0;
                for (const auto& part : *parts_arr) {
                    if (!part.is_object()) continue;
                    const bool is_thought = GetBoolOrDefault(part, "thought", false);
                    if (const auto* tf = FindField(part, "text"); tf && tf->is_string()) {
                        if (is_thought) out_delta.reasoning_delta.append(tf->get<std::string>());
                        else raw_text.append(tf->get<std::string>());
                    }
                    if (const auto* sig_f = FindField(part, "thoughtSignature");
                        sig_f && sig_f->is_string()) {
                        AiThinkingBlock tb;
                        tb.kind = "gemini_thought";
                        tb.signature = sig_f->get<std::string>();
                        out_delta.thinking_blocks.push_back(std::move(tb));
                    }
                    if (const auto* fc = FindField(part, "functionCall"); fc && fc->is_object()) {
                        const std::string fn_name = GetStringOrEmpty(*fc, "name");
                        if (!fn_name.empty()) {
                            AiToolCall tc;
                            const std::string fc_id = GetStringOrEmpty(*fc, "id");
                            if (!fc_id.empty()) {
                                tc.id = fc_id;
                                tc.provider_call_id = fc_id;
                            } else {
                                tc.id = "call_" + std::to_string(++seq);
                            }
                            tc.name = fn_name;
                            if (const auto* args_f = FindField(*fc, "args")) {
                                tc.arguments_json = SafeJsonDump(*args_f);
                            } else {
                                tc.arguments_json = "{}";
                            }
                            out_delta.tool_calls.push_back(std::move(tc));
                        }
                    }
                }
            }
        }
    } else {
        if (const auto* msg = FindField(root, "message"); msg && msg->is_object()) {
            if (const auto* cf = FindField(*msg, "content")) {
                raw_text = ExtractContentText(*cf);
            }
        }
        if (raw_text.empty()) {
            for (const char* k : {"reply", "response", "content", "text"}) {
                if (const auto* f = FindField(root, k); f && f->is_string()) {
                    raw_text = f->get<std::string>();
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
            if (caps.context_length_tokens == 0) {
                if (const auto* lim = FindField(meta, "limits"); lim && lim->is_object()) {
                    caps.context_length_tokens = ReadInt64Any(
                        *lim, {"max_context_window_tokens", "context_length"});
                }
            }
            if (const auto* rf = FindField(meta, "reasoning"); rf && rf->is_boolean()) {
                caps.supports_reasoning = rf->get<bool>();
            }
            if (const auto* tf = FindField(meta, "thinking"); tf && tf->is_boolean()) {
                caps.supports_reasoning = caps.supports_reasoning || tf->get<bool>();
            }
            if (const auto* vf = FindField(meta, "vision"); vf && vf->is_boolean()) {
                caps.supports_vision = vf->get<bool>();
            }
            if (const auto* mf = FindField(meta, "multimodal"); mf && mf->is_boolean()) {
                caps.supports_vision = caps.supports_vision || mf->get<bool>();
            }
            if (const auto* eff_arr = FindField(meta, "supported_reasoning_efforts");
                eff_arr && eff_arr->is_array()) {
                caps.supports_reasoning = true;
                for (const auto& e : *eff_arr) {
                    if (e.is_string()) caps.supported_efforts.push_back(ToLowerCopy(e.get<std::string>()));
                }
            }
            if (const auto* arch = FindField(meta, "architecture"); arch && arch->is_object()) {
                if (const auto* mods = FindField(*arch, "input_modalities"); mods && mods->is_array()) {
                    for (const auto& mod : *mods) {
                        if (mod.is_string() && ToLowerCopy(mod.get<std::string>()) == "image") {
                            caps.supports_vision = true;
                        }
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

namespace {

bool ParseBase64DataUrl(std::string_view raw_url,
                        std::string& out_mime,
                        std::string& out_b64) {
    const std::string trimmed = TrimAscii(raw_url);
    if (!StartsWithInsensitive(trimmed, "data:")) {
        return false;
    }
    const size_t comma = trimmed.find(',');
    if (comma == std::string::npos) {
        return false;
    }
    const std::string_view meta = std::string_view(trimmed).substr(5, comma - 5);
    if (!EndsWithInsensitive(meta, ";base64")) {
        return false;
    }
    const size_t semi = meta.find(';');
    std::string mime = ToLowerCopy(TrimAscii(meta.substr(0, semi)));
    if (mime.empty()) {
        mime = "image/png";
    }
    if (mime.find('/') == std::string::npos) {
        return false;
    }
    const std::string_view raw_payload = std::string_view(trimmed).substr(comma + 1);
    std::string clean_b64;
    clean_b64.reserve(raw_payload.size());
    for (char ch : raw_payload) {
        if (std::isspace(static_cast<unsigned char>(ch)) != 0) {
            continue;
        }
        const unsigned char uch = static_cast<unsigned char>(ch);
        const bool ok_char =
            (uch >= 'A' && uch <= 'Z') ||
            (uch >= 'a' && uch <= 'z') ||
            (uch >= '0' && uch <= '9') ||
            uch == '+' || uch == '/' || uch == '=' ||
            uch == '-' || uch == '_';
        if (!ok_char) {
            return false;
        }
        clean_b64.push_back(ch);
    }
    if (clean_b64.empty()) {
        return false;
    }
    out_mime = std::move(mime);
    out_b64 = std::move(clean_b64);
    return true;
}

bool IsHttpOrHttpsUrl(std::string_view url) noexcept {
    return StartsWithInsensitive(url, "https://") || StartsWithInsensitive(url, "http://");
}

bool IsLegacyClaude3ModelId(std::string_view model_id) {
    const std::string lower = ToLowerCopy(TrimAscii(model_id));
    return StartsWithAscii(lower, "claude-3-") &&
           !ContainsInsensitive(lower, "3-5") &&
           !ContainsInsensitive(lower, "3.5") &&
           !ContainsInsensitive(lower, "3-7") &&
           !ContainsInsensitive(lower, "3.7");
}

struct CanonicalContentPart {
    bool is_image = false;
    std::string text;
    std::string image_url;
    std::string detail = "auto";
    bool has_inline_base64 = false;
    std::string mime_type;
    std::string base64_data;
};

struct CanonicalToolCallSpec {
    std::string id;
    std::string name;
    std::string arguments_json = "{}";
    nlohmann::json arguments_obj = nlohmann::json::object();
    std::string provider_call_id;
    std::string thought_signature;
};

struct CanonicalThinkingSpec {
    std::string kind; // "thinking", "redacted_thinking", "gemini_thought"
    std::string text;
    std::string signature;
};

struct CanonicalMessageSpec {
    std::string role; // "system", "user", "assistant", "tool"
    std::string combined_text;
    std::vector<CanonicalContentPart> parts;
    std::vector<CanonicalToolCallSpec> tool_calls;
    std::vector<CanonicalThinkingSpec> thinking_blocks;
    std::string tool_call_id;
    std::string tool_name;
    std::string tool_output;
    bool tool_is_error = false;

    [[nodiscard]] bool HasImages() const noexcept {
        for (const auto& p : parts) {
            if (p.is_image) return true;
        }
        return false;
    }
};

struct CanonicalToolDefinition {
    std::string name;
    std::string description;
    nlohmann::json parameters = nlohmann::json::object();
};

bool IsValidSignedAnthropicThinking(const CanonicalThinkingSpec& tb) noexcept {
    if (tb.kind == "redacted_thinking") {
        return !tb.text.empty();
    }
    return tb.kind == "thinking" && !tb.text.empty() && !tb.signature.empty();
}

bool ReadOptionalStringField(const nlohmann::json& obj,
                             const char* key,
                             std::string& out_val,
                             std::string& out_err,
                             std::string_view context_label) {
    const auto* f = FindField(obj, key);
    if (!f || f->is_null()) {
        out_val.clear();
        return true;
    }
    if (!f->is_string()) {
        out_err = std::string(context_label) + " field '" + key + "' must be a string.";
        return false;
    }
    out_val = f->get<std::string>();
    return true;
}

bool ParseImagePartFromUrl(std::string_view raw_url,
                           std::string_view raw_detail,
                           CanonicalContentPart& out_part,
                           std::string& out_err) {
    const std::string clean_url = TrimAscii(raw_url);
    if (clean_url.empty()) {
        out_err = "Image content part requires a non-empty URL or data URI.";
        return false;
    }
    out_part = CanonicalContentPart{};
    out_part.is_image = true;
    out_part.image_url = clean_url;
    const std::string clean_detail = TrimAscii(raw_detail);
    out_part.detail = clean_detail.empty() ? "auto" : clean_detail;

    if (StartsWithInsensitive(clean_url, "data:")) {
        if (!ParseBase64DataUrl(clean_url, out_part.mime_type, out_part.base64_data)) {
            out_err = "Image content part contains a malformed base64 data URI.";
            return false;
        }
        out_part.has_inline_base64 = true;
    }
    return true;
}

bool ParseToolCallObject(const nlohmann::json& tc,
                         CanonicalToolCallSpec& out_call,
                         std::string& out_err) {
    if (!tc.is_object()) {
        out_err = "Each entry in 'tool_calls' must be a JSON object.";
        return false;
    }
    const auto* fn_field = FindField(tc, "function");
    if (fn_field && !fn_field->is_null() && !fn_field->is_object()) {
        out_err = "Tool call 'function' field must be a JSON object.";
        return false;
    }
    const nlohmann::json* fn_obj = (fn_field && fn_field->is_object()) ? fn_field : nullptr;

    std::string id_str;
    if (!ReadOptionalStringField(tc, "id", id_str, out_err, "Tool call")) return false;
    if (TrimAscii(id_str).empty()) {
        if (!ReadOptionalStringField(tc, "call_id", id_str, out_err, "Tool call")) return false;
    }
    out_call.id = TrimAscii(id_str);
    if (out_call.id.empty()) {
        out_err = "Tool call requires a non-empty 'id' or 'call_id'.";
        return false;
    }

    std::string name_str;
    if (fn_obj) {
        if (!ReadOptionalStringField(*fn_obj, "name", name_str, out_err, "Tool call function")) {
            return false;
        }
    }
    if (TrimAscii(name_str).empty()) {
        if (!ReadOptionalStringField(tc, "name", name_str, out_err, "Tool call")) return false;
    }
    out_call.name = TrimAscii(name_str);
    if (out_call.name.empty()) {
        out_err = "Tool call requires a non-empty function 'name'.";
        return false;
    }

    const nlohmann::json* args_val = nullptr;
    if (fn_obj) {
        args_val = FindField(*fn_obj, "arguments");
    }
    if (!args_val || args_val->is_null()) args_val = FindField(tc, "arguments");
    if (!args_val || args_val->is_null()) args_val = FindField(tc, "input");
    if (!args_val || args_val->is_null()) args_val = FindField(tc, "args");

    if (!args_val || args_val->is_null()) {
        out_call.arguments_json = "{}";
        out_call.arguments_obj = nlohmann::json::object();
    } else if (args_val->is_string()) {
        const std::string raw_args = args_val->get<std::string>();
        out_call.arguments_json = TrimAscii(raw_args).empty() ? "{}" : raw_args;
        auto parsed_args = nlohmann::json::parse(out_call.arguments_json, nullptr, false);
        out_call.arguments_obj = (!parsed_args.is_discarded() && parsed_args.is_object())
            ? std::move(parsed_args)
            : nlohmann::json::object();
    } else if (args_val->is_object()) {
        out_call.arguments_obj = *args_val;
        out_call.arguments_json = SafeJsonDump(*args_val);
    } else {
        out_err = "Tool call 'arguments' must be a JSON string or object.";
        return false;
    }

    if (!ReadOptionalStringField(tc, "provider_call_id", out_call.provider_call_id, out_err, "Tool call")) {
        return false;
    }
    if (out_call.provider_call_id.empty()) {
        if (!ReadOptionalStringField(tc, "providerCallId", out_call.provider_call_id, out_err, "Tool call")) {
            return false;
        }
    }
    if (!ReadOptionalStringField(tc, "thought_signature", out_call.thought_signature, out_err, "Tool call")) {
        return false;
    }
    if (out_call.thought_signature.empty()) {
        if (!ReadOptionalStringField(tc, "thoughtSignature", out_call.thought_signature, out_err, "Tool call")) {
            return false;
        }
    }
    return true;
}

bool ParseCanonicalTools(const nlohmann::json& tools_json,
                         std::vector<CanonicalToolDefinition>& out_tools,
                         std::string& out_err) {
    out_tools.clear();
    for (size_t i = 0; i < tools_json.size(); ++i) {
        const auto* t_ptr = AtIndex(tools_json, i);
        if (!t_ptr || !t_ptr->is_object()) {
            out_err = "Each entry in 'tools' must be a JSON object.";
            return false;
        }
        const auto& t = *t_ptr;
        if (const auto* type_f = FindField(t, "type"); type_f && !type_f->is_null()) {
            if (!type_f->is_string() || type_f->get<std::string>() != "function") {
                out_err = "Tool 'type' must be the string 'function'.";
                return false;
            }
        }
        const nlohmann::json* fn = nullptr;
        if (const auto* fn_f = FindField(t, "function")) {
            if (!fn_f->is_object()) {
                out_err = "Tool 'function' field must be a JSON object.";
                return false;
            }
            fn = fn_f;
        } else if (FindField(t, "name") != nullptr) {
            fn = &t;
        } else {
            out_err = "Tool definition must contain a 'function' object.";
            return false;
        }

        const auto* name_f = FindField(*fn, "name");
        if (!name_f || !name_f->is_string() || TrimAscii(name_f->get<std::string>()).empty()) {
            out_err = "Tool 'function.name' must be a non-empty string.";
            return false;
        }

        CanonicalToolDefinition def;
        def.name = TrimAscii(name_f->get<std::string>());
        if (!ReadOptionalStringField(*fn, "description", def.description, out_err, "Tool function")) {
            return false;
        }

        const auto* params_f = FindField(*fn, "parameters");
        if (!params_f) {
            params_f = FindField(*fn, "input_schema");
        }
        if (params_f && !params_f->is_null()) {
            if (!params_f->is_object()) {
                out_err = "Tool 'function.parameters' must be a JSON object.";
                return false;
            }
            def.parameters = *params_f;
        } else {
            def.parameters = nlohmann::json::object();
        }
        out_tools.push_back(std::move(def));
    }
    return true;
}

bool ParseCanonicalMessages(const nlohmann::json& msgs_json,
                            std::vector<CanonicalMessageSpec>& out_msgs,
                            std::string& io_system_prompt,
                            std::string& out_err) {
    out_msgs.clear();
    auto append_system_block = [&](std::string_view block) {
        const std::string trimmed = TrimAscii(block);
        if (trimmed.empty()) return;
        if (io_system_prompt.empty()) {
            io_system_prompt = trimmed;
        } else if (io_system_prompt != trimmed) {
            io_system_prompt.append("\n\n");
            io_system_prompt.append(trimmed);
        }
    };

    for (size_t i = 0; i < msgs_json.size(); ++i) {
        const auto* m_ptr = AtIndex(msgs_json, i);
        if (!m_ptr || !m_ptr->is_object()) {
            out_err = "Each entry in 'messages' must be a JSON object.";
            return false;
        }
        const auto& m = *m_ptr;

        std::string item_type;
        if (!ReadOptionalStringField(m, "type", item_type, out_err, "Message")) return false;

        std::string role;
        if (const auto* role_f = FindField(m, "role")) {
            if (!role_f->is_string()) {
                out_err = "Message 'role' must be a string.";
                return false;
            }
            role = TrimAscii(role_f->get<std::string>());
            if (role.empty()) {
                out_err = "Message 'role' must not be empty.";
                return false;
            }
        } else if (item_type == "function_call_output") {
            role = "tool";
        } else if (item_type == "function_call") {
            role = "assistant";
        } else {
            role = "user";
        }

        if (role == "developer") {
            role = "system";
        }
        if (role != "system" && role != "user" && role != "assistant" && role != "tool") {
            out_err = "Unsupported message 'role' value.";
            return false;
        }

        if (role == "system") {
            const auto* cf = FindField(m, "content");
            if (cf && !cf->is_null()) {
                if (cf->is_string()) {
                    append_system_block(cf->get<std::string>());
                } else if (cf->is_array()) {
                    for (const auto& part : *cf) {
                        if (!part.is_object()) {
                            out_err = "System message content part must be a JSON object.";
                            return false;
                        }
                        std::string pt;
                        if (!ReadOptionalStringField(part, "text", pt, out_err, "System content part")) {
                            return false;
                        }
                        append_system_block(pt);
                    }
                } else {
                    out_err = "System message 'content' must be a string, array, or null.";
                    return false;
                }
            }
            continue;
        }

        if (role == "tool") {
            CanonicalMessageSpec spec;
            spec.role = "tool";

            std::string cid;
            if (!ReadOptionalStringField(m, "tool_call_id", cid, out_err, "Tool message")) return false;
            if (TrimAscii(cid).empty()) {
                if (!ReadOptionalStringField(m, "call_id", cid, out_err, "Tool message")) return false;
            }
            if (TrimAscii(cid).empty()) {
                if (!ReadOptionalStringField(m, "tool_use_id", cid, out_err, "Tool message")) return false;
            }
            spec.tool_call_id = TrimAscii(cid);
            if (spec.tool_call_id.empty()) {
                out_err = "Tool message requires a non-empty 'tool_call_id' or 'call_id'.";
                return false;
            }

            if (!ReadOptionalStringField(m, "name", spec.tool_name, out_err, "Tool message")) return false;
            if (TrimAscii(spec.tool_name).empty()) {
                if (!ReadOptionalStringField(m, "tool_name", spec.tool_name, out_err, "Tool message")) {
                    return false;
                }
            }
            if (TrimAscii(spec.tool_name).empty()) {
                if (!ReadOptionalStringField(m, "toolName", spec.tool_name, out_err, "Tool message")) {
                    return false;
                }
            }
            spec.tool_name = TrimAscii(spec.tool_name);

            const auto* cf = FindField(m, "content");
            const auto* of = FindField(m, "output");
            if (cf && !cf->is_null()) {
                if (cf->is_string()) {
                    spec.tool_output = cf->get<std::string>();
                } else if (cf->is_array()) {
                    for (const auto& part : *cf) {
                        if (!part.is_object()) {
                            out_err = "Tool message content part must be a JSON object.";
                            return false;
                        }
                        if (const auto* tf = FindField(part, "text")) {
                            if (!tf->is_string()) {
                                out_err = "Tool content part 'text' must be a string.";
                                return false;
                            }
                            spec.tool_output.append(tf->get<std::string>());
                        } else if (const auto* pcf = FindField(part, "content")) {
                            if (!pcf->is_string()) {
                                out_err = "Tool content part 'content' must be a string.";
                                return false;
                            }
                            spec.tool_output.append(pcf->get<std::string>());
                        }
                    }
                } else {
                    out_err = "Tool message 'content' must be a string, array, or null.";
                    return false;
                }
            } else if (of && !of->is_null()) {
                if (of->is_string()) {
                    spec.tool_output = of->get<std::string>();
                } else if (of->is_object() || of->is_array()) {
                    spec.tool_output = SafeJsonDump(*of);
                } else {
                    out_err = "Tool message 'output' must be a string, array, or object.";
                    return false;
                }
            }

            if (const auto* err_f = FindField(m, "is_error"); err_f && !err_f->is_null()) {
                if (!err_f->is_boolean()) {
                    out_err = "Tool message 'is_error' must be a boolean.";
                    return false;
                }
                spec.tool_is_error = err_f->get<bool>();
            }
            out_msgs.push_back(std::move(spec));
            continue;
        }

        // User or Assistant message
        CanonicalMessageSpec spec;
        spec.role = role;

        if (item_type == "function_call" && role == "assistant") {
            CanonicalToolCallSpec tc_spec;
            if (!ParseToolCallObject(m, tc_spec, out_err)) return false;
            spec.tool_calls.push_back(std::move(tc_spec));
            out_msgs.push_back(std::move(spec));
            continue;
        }

        auto append_text_part = [&](std::string text_val) {
            if (text_val.empty()) return;
            spec.combined_text.append(text_val);
            CanonicalContentPart p;
            p.is_image = false;
            p.text = std::move(text_val);
            spec.parts.push_back(std::move(p));
        };

        if (const auto* cf = FindField(m, "content"); cf && !cf->is_null()) {
            if (cf->is_string()) {
                append_text_part(cf->get<std::string>());
            } else if (cf->is_array()) {
                for (const auto& part : *cf) {
                    if (!part.is_object()) {
                        out_err = "Message content part must be a JSON object.";
                        return false;
                    }
                    std::string ptype;
                    if (!ReadOptionalStringField(part, "type", ptype, out_err, "Content part")) {
                        return false;
                    }
                    if (ptype == "text" || ptype == "input_text" || ptype == "output_text" ||
                        (ptype.empty() && (FindField(part, "text") != nullptr ||
                                           FindField(part, "content") != nullptr))) {
                        const auto* tf = FindField(part, "text");
                        if (!tf && ptype.empty()) tf = FindField(part, "content");
                        if (!tf || !tf->is_string()) {
                            out_err = "Text content part requires a string 'text' field.";
                            return false;
                        }
                        append_text_part(tf->get<std::string>());
                    } else if (ptype == "image_url" ||
                               (ptype.empty() && FindField(part, "image_url") != nullptr)) {
                        if (role != "user") {
                            out_err = "Image content parts are only supported on 'user' messages.";
                            return false;
                        }
                        const auto* iu = FindField(part, "image_url");
                        if (!iu) {
                            out_err = "Content part of type 'image_url' is missing 'image_url'.";
                            return false;
                        }
                        std::string url_str;
                        std::string detail_str;
                        if (!ReadOptionalStringField(part, "detail", detail_str, out_err, "Image part")) {
                            return false;
                        }
                        if (iu->is_string()) {
                            url_str = iu->get<std::string>();
                        } else if (iu->is_object()) {
                            const auto* uf = FindField(*iu, "url");
                            if (!uf || !uf->is_string()) {
                                out_err = "Part 'image_url.url' must be a non-empty string.";
                                return false;
                            }
                            url_str = uf->get<std::string>();
                            std::string inner_detail;
                            if (!ReadOptionalStringField(*iu, "detail", inner_detail, out_err, "image_url")) {
                                return false;
                            }
                            if (!inner_detail.empty()) detail_str = std::move(inner_detail);
                        } else {
                            out_err = "Part 'image_url' must be an object or string.";
                            return false;
                        }
                        CanonicalContentPart img_part;
                        if (!ParseImagePartFromUrl(url_str, detail_str, img_part, out_err)) {
                            return false;
                        }
                        spec.parts.push_back(std::move(img_part));
                    } else if (ptype == "input_image") {
                        if (role != "user") {
                            out_err = "Image content parts are only supported on 'user' messages.";
                            return false;
                        }
                        std::string detail_str;
                        if (!ReadOptionalStringField(part, "detail", detail_str, out_err, "input_image")) {
                            return false;
                        }
                        std::string url_str;
                        if (const auto* iu = FindField(part, "image_url"); iu && !iu->is_null()) {
                            if (iu->is_string()) {
                                url_str = iu->get<std::string>();
                            } else if (iu->is_object()) {
                                const auto* uf = FindField(*iu, "url");
                                if (!uf || !uf->is_string()) {
                                    out_err = "Part 'input_image.image_url.url' must be a string.";
                                    return false;
                                }
                                url_str = uf->get<std::string>();
                                std::string inner_detail;
                                if (!ReadOptionalStringField(*iu, "detail", inner_detail, out_err, "image_url")) {
                                    return false;
                                }
                                if (!inner_detail.empty()) detail_str = std::move(inner_detail);
                            } else {
                                out_err = "Part 'input_image.image_url' must be a string or object.";
                                return false;
                            }
                        } else {
                            if (!ReadOptionalStringField(part, "url", url_str, out_err, "input_image")) {
                                return false;
                            }
                        }
                        CanonicalContentPart img_part;
                        if (!ParseImagePartFromUrl(url_str, detail_str, img_part, out_err)) {
                            return false;
                        }
                        spec.parts.push_back(std::move(img_part));
                    } else if (ptype == "image" && FindField(part, "source") != nullptr) {
                        if (role != "user") {
                            out_err = "Image content parts are only supported on 'user' messages.";
                            return false;
                        }
                        const auto* src = FindField(part, "source");
                        if (!src || !src->is_object()) {
                            out_err = "Image part 'source' must be a JSON object.";
                            return false;
                        }
                        std::string stype;
                        if (!ReadOptionalStringField(*src, "type", stype, out_err, "Image source")) {
                            return false;
                        }
                        CanonicalContentPart img_part;
                        if (stype == "url") {
                            std::string surl;
                            if (!ReadOptionalStringField(*src, "url", surl, out_err, "Image source")) {
                                return false;
                            }
                            if (!ParseImagePartFromUrl(surl, "auto", img_part, out_err)) return false;
                        } else {
                            std::string smime;
                            std::string sdata;
                            if (!ReadOptionalStringField(*src, "media_type", smime, out_err, "Image source") ||
                                !ReadOptionalStringField(*src, "data", sdata, out_err, "Image source")) {
                                return false;
                            }
                            const std::string data_uri = "data:" +
                                (TrimAscii(smime).empty() ? std::string("image/png") : TrimAscii(smime)) +
                                ";base64," + TrimAscii(sdata);
                            if (!ParseImagePartFromUrl(data_uri, "auto", img_part, out_err)) return false;
                        }
                        spec.parts.push_back(std::move(img_part));
                    } else if (const auto* inl = FindField(part, "inlineData")) {
                        if (role != "user") {
                            out_err = "Image content parts are only supported on 'user' messages.";
                            return false;
                        }
                        if (!inl->is_object()) {
                            out_err = "Part 'inlineData' must be a JSON object.";
                            return false;
                        }
                        std::string imime;
                        std::string idata;
                        if (!ReadOptionalStringField(*inl, "mimeType", imime, out_err, "inlineData") ||
                            !ReadOptionalStringField(*inl, "data", idata, out_err, "inlineData")) {
                            return false;
                        }
                        const std::string data_uri = "data:" +
                            (TrimAscii(imime).empty() ? std::string("image/png") : TrimAscii(imime)) +
                            ";base64," + TrimAscii(idata);
                        CanonicalContentPart img_part;
                        if (!ParseImagePartFromUrl(data_uri, "auto", img_part, out_err)) return false;
                        spec.parts.push_back(std::move(img_part));
                    } else if (role == "assistant" &&
                               (ptype == "thinking" || ptype == "redacted_thinking")) {
                        CanonicalThinkingSpec tb;
                        tb.kind = ptype;
                        if (ptype == "redacted_thinking") {
                            if (!ReadOptionalStringField(part, "data", tb.text, out_err, "redacted_thinking")) {
                                return false;
                            }
                        } else {
                            if (!ReadOptionalStringField(part, "thinking", tb.text, out_err, "thinking") ||
                                !ReadOptionalStringField(part, "signature", tb.signature, out_err, "thinking")) {
                                return false;
                            }
                        }
                        spec.thinking_blocks.push_back(std::move(tb));
                    } else if (role == "assistant" && ptype == "tool_use") {
                        CanonicalToolCallSpec tc_spec;
                        if (!ParseToolCallObject(part, tc_spec, out_err)) return false;
                        spec.tool_calls.push_back(std::move(tc_spec));
                    } else {
                        out_err = "Unsupported message content part structure.";
                        return false;
                    }
                }
            } else {
                out_err = "Message 'content' must be a string, array, or null.";
                return false;
            }
        }

        if (const auto* imgs_f = FindField(m, "images"); imgs_f && !imgs_f->is_null()) {
            if (!imgs_f->is_array()) {
                out_err = "Message 'images' field must be a JSON array.";
                return false;
            }
            if (!imgs_f->empty() && role != "user") {
                out_err = "Message 'images' are only supported on 'user' messages.";
                return false;
            }
            for (const auto& img_entry : *imgs_f) {
                CanonicalContentPart img_part;
                if (img_entry.is_string()) {
                    if (!ParseImagePartFromUrl(img_entry.get<std::string>(), "auto", img_part, out_err)) {
                        return false;
                    }
                } else if (img_entry.is_object()) {
                    std::string durl;
                    if (!ReadOptionalStringField(img_entry, "dataUrl", durl, out_err, "Image attachment")) {
                        return false;
                    }
                    if (TrimAscii(durl).empty()) {
                        if (!ReadOptionalStringField(img_entry, "url", durl, out_err, "Image attachment")) {
                            return false;
                        }
                    }
                    std::string det;
                    if (!ReadOptionalStringField(img_entry, "detail", det, out_err, "Image attachment")) {
                        return false;
                    }
                    if (!TrimAscii(durl).empty()) {
                        if (!ParseImagePartFromUrl(durl, det, img_part, out_err)) return false;
                    } else {
                        std::string mime;
                        std::string b64;
                        if (!ReadOptionalStringField(img_entry, "mimeType", mime, out_err, "Image attachment")) {
                            return false;
                        }
                        if (TrimAscii(mime).empty()) {
                            if (!ReadOptionalStringField(img_entry, "mime_type", mime, out_err, "Image attachment")) {
                                return false;
                            }
                        }
                        if (!ReadOptionalStringField(img_entry, "base64Data", b64, out_err, "Image attachment")) {
                            return false;
                        }
                        if (TrimAscii(b64).empty()) {
                            if (!ReadOptionalStringField(img_entry, "data", b64, out_err, "Image attachment")) {
                                return false;
                            }
                        }
                        const std::string built_uri = "data:" +
                            (TrimAscii(mime).empty() ? std::string("image/png") : TrimAscii(mime)) +
                            ";base64," + TrimAscii(b64);
                        if (!ParseImagePartFromUrl(built_uri, det, img_part, out_err)) return false;
                    }
                } else {
                    out_err = "Each entry in 'images' must be a string or JSON object.";
                    return false;
                }
                spec.parts.push_back(std::move(img_part));
            }
        }

        const auto* tcs_f = FindField(m, "tool_calls");
        if (!tcs_f) tcs_f = FindField(m, "toolCalls");
        if (tcs_f && !tcs_f->is_null()) {
            if (!tcs_f->is_array()) {
                out_err = "Message 'tool_calls' must be a JSON array.";
                return false;
            }
            if (!tcs_f->empty() && role != "assistant") {
                out_err = "Only 'assistant' messages may contain 'tool_calls'.";
                return false;
            }
            for (const auto& tc_entry : *tcs_f) {
                CanonicalToolCallSpec tc_spec;
                if (!ParseToolCallObject(tc_entry, tc_spec, out_err)) return false;
                spec.tool_calls.push_back(std::move(tc_spec));
            }
        }

        const auto* tbs_f = FindField(m, "thinking_blocks");
        if (!tbs_f) tbs_f = FindField(m, "thinkingBlocks");
        if (tbs_f && !tbs_f->is_null()) {
            if (!tbs_f->is_array()) {
                out_err = "Message 'thinking_blocks' must be a JSON array.";
                return false;
            }
            for (const auto& tb_entry : *tbs_f) {
                if (!tb_entry.is_object()) {
                    out_err = "Each entry in 'thinking_blocks' must be a JSON object.";
                    return false;
                }
                CanonicalThinkingSpec tb;
                if (!ReadOptionalStringField(tb_entry, "kind", tb.kind, out_err, "thinking_block")) {
                    return false;
                }
                if (tb.kind.empty()) {
                    if (!ReadOptionalStringField(tb_entry, "type", tb.kind, out_err, "thinking_block")) {
                        return false;
                    }
                }
                if (!ReadOptionalStringField(tb_entry, "text", tb.text, out_err, "thinking_block")) {
                    return false;
                }
                if (tb.text.empty()) {
                    if (!ReadOptionalStringField(tb_entry, "thinking", tb.text, out_err, "thinking_block")) {
                        return false;
                    }
                }
                if (tb.text.empty()) {
                    if (!ReadOptionalStringField(tb_entry, "data", tb.text, out_err, "thinking_block")) {
                        return false;
                    }
                }
                if (!ReadOptionalStringField(tb_entry, "signature", tb.signature, out_err, "thinking_block")) {
                    return false;
                }
                spec.thinking_blocks.push_back(std::move(tb));
            }
        }

        out_msgs.push_back(std::move(spec));
    }
    return true;
}

void AppendMergedBlocksTurn(nlohmann::json& turns_array,
                            const char* blocks_key,
                            std::string_view role,
                            nlohmann::json&& blocks) {
    if (!blocks.is_array() || blocks.empty()) {
        return;
    }
    if (!turns_array.empty()) {
        auto& last = turns_array.back();
        if (GetStringOrEmpty(last, "role") == role) {
            auto& existing = last[blocks_key];
            for (auto& b : blocks) {
                existing.push_back(std::move(b));
            }
            return;
        }
    }
    nlohmann::json turn = nlohmann::json::object();
    turn["role"] = role;
    turn[blocks_key] = std::move(blocks);
    turns_array.push_back(std::move(turn));
}

} // namespace

BuiltChatRequest BuildChatRequestJson(std::string_view canonical_request_json) {
    BuiltChatRequest res;
    auto req = nlohmann::json::parse(canonical_request_json, nullptr, false);
    if (req.is_discarded() || !req.is_object()) {
        res.error_message = "Invalid request spec JSON: root must be a JSON object.";
        return res;
    }

    AiApiDialect dialect = AiApiDialect::OpenAiChatSse;
    if (const auto* df = FindField(req, "dialect"); df && !df->is_null()) {
        if (df->is_number_integer() || df->is_number_unsigned()) {
            const int64_t d_val = ReadInt64Any(req, {"dialect"});
            if (d_val < 0 || d_val > 4) {
                res.error_message = "Unsupported 'dialect' enum value.";
                return res;
            }
            dialect = static_cast<AiApiDialect>(static_cast<int32_t>(d_val));
        } else if (df->is_string()) {
            const std::string ds = ToLowerCopy(TrimAscii(df->get<std::string>()));
            if (ds.empty() || ds == "openai_chat" || ds == "openai_chat_sse") {
                dialect = AiApiDialect::OpenAiChatSse;
            } else if (ds == "openai_responses" || ds == "openai_responses_sse") {
                dialect = AiApiDialect::OpenAiResponsesSse;
            } else if (ds == "anthropic" || ds == "anthropic_messages" || ds == "anthropic_messages_sse") {
                dialect = AiApiDialect::AnthropicMessagesSse;
            } else if (ds == "gemini" || ds == "gemini_sse" || ds == "gemini_generate_content_sse") {
                dialect = AiApiDialect::GeminiGenerateContentSse;
            } else if (ds == "webhook" || ds == "custom_webhook" || ds == "custom_webhook_json") {
                dialect = AiApiDialect::CustomWebhookJson;
            } else {
                res.error_message = "Unsupported 'dialect' string identifier.";
                return res;
            }
        } else {
            res.error_message = "Field 'dialect' must be an integer or string.";
            return res;
        }
    }
    res.dialect = dialect;

    std::string base_url;
    std::string api_key;
    std::string model;
    std::string sys_prompt;
    std::string raw_effort;
    if (!ReadOptionalStringField(req, "baseUrl", base_url, res.error_message, "Request") ||
        !ReadOptionalStringField(req, "apiKey", api_key, res.error_message, "Request") ||
        !ReadOptionalStringField(req, "model", model, res.error_message, "Request") ||
        !ReadOptionalStringField(req, "systemPrompt", sys_prompt, res.error_message, "Request") ||
        !ReadOptionalStringField(req, "reasoningEffort", raw_effort, res.error_message, "Request")) {
        return res;
    }
    model = TrimAscii(model);
    sys_prompt = TrimAscii(sys_prompt);
    const std::string effort = ToLowerCopy(TrimAscii(raw_effort));

    bool stream = true;
    if (const auto* sf = FindField(req, "stream"); sf && !sf->is_null()) {
        if (!sf->is_boolean()) {
            res.error_message = "Field 'stream' must be a boolean.";
            return res;
        }
        stream = sf->get<bool>();
    }

    double temperature = 0.3;
    if (const auto* tf = FindField(req, "temperature"); tf && !tf->is_null()) {
        if (!tf->is_number()) {
            res.error_message = "Field 'temperature' must be a finite number.";
            return res;
        }
        temperature = tf->get<double>();
        if (!std::isfinite(temperature)) {
            res.error_message = "Field 'temperature' must be a finite number.";
            return res;
        }
    }

    std::vector<CanonicalMessageSpec> parsed_msgs;
    if (const auto* mf = FindField(req, "messages"); mf && !mf->is_null()) {
        if (!mf->is_array()) {
            res.error_message = "Field 'messages' must be a JSON array.";
            return res;
        }
        if (!ParseCanonicalMessages(*mf, parsed_msgs, sys_prompt, res.error_message)) {
            return res;
        }
    }

    std::vector<CanonicalToolDefinition> parsed_tools;
    if (const auto* tools_f = FindField(req, "tools"); tools_f && !tools_f->is_null()) {
        if (!tools_f->is_array()) {
            res.error_message = "Field 'tools' must be a JSON array.";
            return res;
        }
        if (!ParseCanonicalTools(*tools_f, parsed_tools, res.error_message)) {
            return res;
        }
    }

    std::string trimmed_base = TrimAscii(base_url);
    while (!trimmed_base.empty() && trimmed_base.back() == '/') trimmed_base.pop_back();

    res.headers.push_back({"Content-Type", "application/json"});

    if (dialect == AiApiDialect::AnthropicMessagesSse) {
        if (EndsWithInsensitive(trimmed_base, "/messages")) {
            res.url = trimmed_base;
        } else if (EndsWithInsensitive(trimmed_base, "/v1")) {
            res.url = trimmed_base + "/messages";
        } else {
            res.url = trimmed_base + "/v1/messages";
        }
        res.headers.push_back({"anthropic-version", "2023-06-01"});
        if (!api_key.empty()) res.headers.push_back({"x-api-key", api_key});

        nlohmann::json body = nlohmann::json::object();
        body["model"] = model;
        body["stream"] = stream;
        if (!sys_prompt.empty()) body["system"] = sys_prompt;

        int32_t budget = 0;
        int32_t max_tokens = IsLegacyClaude3ModelId(model) ? 4096 : 8192;
        if (effort == "low") { budget = 2048; max_tokens = 8192; }
        else if (effort == "medium") { budget = 4096; max_tokens = 12288; }
        else if (effort == "high") { budget = 8192; max_tokens = 16384; }
        else if (effort == "xhigh" || effort == "extra") { budget = 16384; max_tokens = 24576; }

        if (budget > 0) {
            for (const auto& m : parsed_msgs) {
                if (m.role == "assistant" && !m.tool_calls.empty()) {
                    const bool has_signed = std::any_of(
                        m.thinking_blocks.begin(),
                        m.thinking_blocks.end(),
                        IsValidSignedAnthropicThinking);
                    if (!has_signed) {
                        budget = 0;
                        max_tokens = IsLegacyClaude3ModelId(model) ? 4096 : 8192;
                        break;
                    }
                }
            }
        }

        body["max_tokens"] = max_tokens;
        if (budget > 0) {
            body["thinking"] = nlohmann::json{{"type", "enabled"}, {"budget_tokens", budget}};
        } else {
            body["temperature"] = std::clamp(temperature, 0.0, 1.0);
        }

        nlohmann::json ant_msgs = nlohmann::json::array();
        for (const auto& m : parsed_msgs) {
            if (m.role == "tool") {
                nlohmann::json res_block = nlohmann::json{
                    {"type", "tool_result"},
                    {"tool_use_id", m.tool_call_id},
                    {"content", m.tool_output},
                };
                if (m.tool_is_error) {
                    res_block["is_error"] = true;
                }
                AppendMergedBlocksTurn(
                    ant_msgs, "content", "user", nlohmann::json::array({std::move(res_block)}));
                continue;
            }

            if (m.role == "assistant") {
                nlohmann::json blocks = nlohmann::json::array();
                for (const auto& tb : m.thinking_blocks) {
                    if (!IsValidSignedAnthropicThinking(tb)) continue;
                    if (tb.kind == "redacted_thinking") {
                        blocks.push_back(nlohmann::json{
                            {"type", "redacted_thinking"},
                            {"data", tb.text},
                        });
                    } else {
                        blocks.push_back(nlohmann::json{
                            {"type", "thinking"},
                            {"thinking", tb.text},
                            {"signature", tb.signature},
                        });
                    }
                }
                if (!TrimAscii(m.combined_text).empty()) {
                    blocks.push_back(nlohmann::json{
                        {"type", "text"},
                        {"text", m.combined_text},
                    });
                }
                for (const auto& tc : m.tool_calls) {
                    blocks.push_back(nlohmann::json{
                        {"type", "tool_use"},
                        {"id", tc.id},
                        {"name", tc.name},
                        {"input", tc.arguments_obj},
                    });
                }
                AppendMergedBlocksTurn(ant_msgs, "content", "assistant", std::move(blocks));
                continue;
            }

            // User message
            nlohmann::json blocks = nlohmann::json::array();
            for (const auto& p : m.parts) {
                if (!p.is_image) {
                    if (!TrimAscii(p.text).empty()) {
                        blocks.push_back(nlohmann::json{
                            {"type", "text"},
                            {"text", p.text},
                        });
                    }
                    continue;
                }
                if (p.has_inline_base64) {
                    blocks.push_back(nlohmann::json{
                        {"type", "image"},
                        {"source", nlohmann::json{
                            {"type", "base64"},
                            {"media_type", p.mime_type},
                            {"data", p.base64_data},
                        }},
                    });
                } else if (IsHttpOrHttpsUrl(p.image_url)) {
                    blocks.push_back(nlohmann::json{
                        {"type", "image"},
                        {"source", nlohmann::json{
                            {"type", "url"},
                            {"url", p.image_url},
                        }},
                    });
                } else {
                    res.error_message =
                        "Anthropic image part requires a base64 data URI or http(s) URL.";
                    return res;
                }
            }
            AppendMergedBlocksTurn(ant_msgs, "content", "user", std::move(blocks));
        }

        while (!ant_msgs.empty() && GetStringOrEmpty(ant_msgs.front(), "role") != "user") {
            ant_msgs.erase(ant_msgs.begin());
        }
        body["messages"] = std::move(ant_msgs);

        if (!parsed_tools.empty()) {
            nlohmann::json ant_tools = nlohmann::json::array();
            for (const auto& t : parsed_tools) {
                nlohmann::json schema = t.parameters;
                if (schema.empty()) {
                    schema = nlohmann::json{
                        {"type", "object"},
                        {"properties", nlohmann::json::object()},
                    };
                }
                ant_tools.push_back(nlohmann::json{
                    {"name", t.name},
                    {"description", t.description},
                    {"input_schema", std::move(schema)},
                });
            }
            body["tools"] = std::move(ant_tools);
            body["tool_choice"] = nlohmann::json{{"type", "auto"}};
        }
        res.body_json = SafeJsonDump(body);
        res.ok = true;
        return res;
    }

    if (dialect == AiApiDialect::GeminiGenerateContentSse) {
        std::string clean_model = model;
        if (StartsWithInsensitive(clean_model, "models/")) {
            clean_model.erase(0, 7);
        }
        const std::string action = stream ? ":streamGenerateContent?alt=sse" : ":generateContent";
        if (EndsWithInsensitive(trimmed_base, "/models")) {
            res.url = trimmed_base + "/" + clean_model + action;
        } else {
            res.url = trimmed_base + "/models/" + clean_model + action;
        }
        if (!api_key.empty()) res.headers.push_back({"x-goog-api-key", api_key});

        nlohmann::json body = nlohmann::json::object();
        if (!sys_prompt.empty()) {
            body["systemInstruction"] = nlohmann::json{
                {"parts", nlohmann::json::array({nlohmann::json{{"text", sys_prompt}}})},
            };
        }
        nlohmann::json gen_cfg = nlohmann::json::object();
        if (!ContainsInsensitive(clean_model, "gemini-4")) {
            gen_cfg["temperature"] = std::clamp(temperature, 0.0, 2.0);
        }
        if (!effort.empty() && effort != "default") {
            nlohmann::json tcfg = nlohmann::json{{"includeThoughts", true}};
            if (ContainsInsensitive(clean_model, "gemini-3") ||
                ContainsInsensitive(clean_model, "gemini-4")) {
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

        std::unordered_map<std::string, const CanonicalToolCallSpec*> call_by_id;
        for (const auto& m : parsed_msgs) {
            if (m.role == "assistant") {
                for (const auto& tc : m.tool_calls) {
                    if (!tc.id.empty()) {
                        call_by_id[tc.id] = &tc;
                    }
                }
            }
        }

        nlohmann::json contents = nlohmann::json::array();
        for (const auto& m : parsed_msgs) {
            if (m.role == "tool") {
                const auto it = call_by_id.find(m.tool_call_id);
                const CanonicalToolCallSpec* matched = (it != call_by_id.end()) ? it->second : nullptr;
                const std::string fn_name = !m.tool_name.empty()
                    ? m.tool_name
                    : (matched ? matched->name : std::string());
                if (fn_name.empty()) {
                    res.error_message =
                        "Gemini tool result message requires a matching assistant tool_call id or explicit tool 'name'.";
                    return res;
                }

                nlohmann::json resp_obj = nlohmann::json::object();
                auto parsed_out = nlohmann::json::parse(m.tool_output, nullptr, false);
                if (!parsed_out.is_discarded() && parsed_out.is_object()) {
                    resp_obj = std::move(parsed_out);
                } else if (!parsed_out.is_discarded() && parsed_out.is_array()) {
                    resp_obj["result"] = std::move(parsed_out);
                } else {
                    resp_obj["result"] = m.tool_output;
                }

                nlohmann::json fr_obj = nlohmann::json{
                    {"name", fn_name},
                    {"response", std::move(resp_obj)},
                };
                if (matched && !matched->provider_call_id.empty()) {
                    fr_obj["id"] = matched->provider_call_id;
                }
                AppendMergedBlocksTurn(
                    contents,
                    "parts",
                    "user",
                    nlohmann::json::array({nlohmann::json{{"functionResponse", std::move(fr_obj)}}}));
                continue;
            }

            if (m.role == "assistant") {
                nlohmann::json parts = nlohmann::json::array();
                std::string gemini_sig;
                for (const auto& tb : m.thinking_blocks) {
                    if (tb.kind == "gemini_thought" && !tb.signature.empty()) {
                        gemini_sig = tb.signature;
                    }
                }
                if (!TrimAscii(m.combined_text).empty()) {
                    nlohmann::json text_part = nlohmann::json{{"text", m.combined_text}};
                    if (m.tool_calls.empty() && !gemini_sig.empty()) {
                        text_part["thoughtSignature"] = gemini_sig;
                    }
                    parts.push_back(std::move(text_part));
                } else if (m.tool_calls.empty() && !gemini_sig.empty()) {
                    parts.push_back(nlohmann::json{{"thoughtSignature", gemini_sig}});
                }

                const bool any_tc_has_sig = std::any_of(
                    m.tool_calls.begin(),
                    m.tool_calls.end(),
                    [](const CanonicalToolCallSpec& tc) { return !tc.thought_signature.empty(); });
                bool attached_fallback_sig = false;
                for (const auto& tc : m.tool_calls) {
                    nlohmann::json fc_obj = nlohmann::json{
                        {"name", tc.name},
                        {"args", tc.arguments_obj},
                    };
                    if (!tc.provider_call_id.empty()) {
                        fc_obj["id"] = tc.provider_call_id;
                    }
                    nlohmann::json part_obj = nlohmann::json{{"functionCall", std::move(fc_obj)}};
                    if (!tc.thought_signature.empty()) {
                        part_obj["thoughtSignature"] = tc.thought_signature;
                    } else if (!any_tc_has_sig && !attached_fallback_sig && !gemini_sig.empty()) {
                        part_obj["thoughtSignature"] = gemini_sig;
                        attached_fallback_sig = true;
                    }
                    parts.push_back(std::move(part_obj));
                }
                AppendMergedBlocksTurn(contents, "parts", "model", std::move(parts));
                continue;
            }

            // User message
            nlohmann::json parts = nlohmann::json::array();
            for (const auto& p : m.parts) {
                if (!p.is_image) {
                    if (!TrimAscii(p.text).empty()) {
                        parts.push_back(nlohmann::json{{"text", p.text}});
                    }
                    continue;
                }
                if (p.has_inline_base64) {
                    parts.push_back(nlohmann::json{
                        {"inlineData", nlohmann::json{
                            {"mimeType", p.mime_type},
                            {"data", p.base64_data},
                        }},
                    });
                } else if (IsHttpOrHttpsUrl(p.image_url)) {
                    parts.push_back(nlohmann::json{
                        {"fileData", nlohmann::json{
                            {"fileUri", p.image_url},
                        }},
                    });
                } else {
                    res.error_message =
                        "Gemini image part requires a base64 data URI or http(s) file URI.";
                    return res;
                }
            }
            AppendMergedBlocksTurn(contents, "parts", "user", std::move(parts));
        }

        while (!contents.empty() && GetStringOrEmpty(contents.front(), "role") != "user") {
            contents.erase(contents.begin());
        }
        body["contents"] = std::move(contents);

        if (!parsed_tools.empty()) {
            nlohmann::json decls = nlohmann::json::array();
            for (const auto& t : parsed_tools) {
                nlohmann::json decl = nlohmann::json{
                    {"name", t.name},
                    {"description", t.description},
                };
                if (!t.parameters.empty()) {
                    nlohmann::json sanitized = SanitizeGeminiSchema(t.parameters, true);
                    if (!sanitized.empty()) {
                        decl["parameters"] = std::move(sanitized);
                    }
                }
                decls.push_back(std::move(decl));
            }
            body["tools"] = nlohmann::json::array({nlohmann::json{{"functionDeclarations", std::move(decls)}}});
            body["toolConfig"] = nlohmann::json{
                {"functionCallingConfig", nlohmann::json{{"mode", "AUTO"}}},
            };
        }
        res.body_json = SafeJsonDump(body);
        res.ok = true;
        return res;
    }

    if (dialect == AiApiDialect::OpenAiResponsesSse) {
        if (EndsWithInsensitive(trimmed_base, "/responses")) {
            res.url = trimmed_base;
        } else {
            res.url = trimmed_base + "/responses";
        }
        if (!api_key.empty()) res.headers.push_back({"Authorization", "Bearer " + api_key});
        nlohmann::json body = nlohmann::json::object();
        body["model"] = model;
        body["stream"] = stream;
        if (!sys_prompt.empty()) body["instructions"] = sys_prompt;
        if (!effort.empty() && effort != "default") {
            body["reasoning"] = nlohmann::json{{"effort", effort == "extra" ? "xhigh" : effort}};
        }

        nlohmann::json input = nlohmann::json::array();
        for (const auto& m : parsed_msgs) {
            if (m.role == "tool") {
                input.push_back(nlohmann::json{
                    {"type", "function_call_output"},
                    {"call_id", m.tool_call_id},
                    {"output", m.tool_output},
                });
                continue;
            }
            if (m.role == "assistant" && !m.tool_calls.empty()) {
                if (!TrimAscii(m.combined_text).empty()) {
                    input.push_back(nlohmann::json{
                        {"role", "assistant"},
                        {"content", m.combined_text},
                    });
                }
                for (const auto& tc : m.tool_calls) {
                    input.push_back(nlohmann::json{
                        {"type", "function_call"},
                        {"call_id", tc.id},
                        {"name", tc.name},
                        {"arguments", tc.arguments_json},
                    });
                }
                continue;
            }

            const bool has_images = m.HasImages();
            if (TrimAscii(m.combined_text).empty() && !has_images) {
                continue;
            }
            if (has_images) {
                nlohmann::json content_parts = nlohmann::json::array();
                for (const auto& p : m.parts) {
                    if (!p.is_image) {
                        if (!TrimAscii(p.text).empty()) {
                            content_parts.push_back(nlohmann::json{
                                {"type", "input_text"},
                                {"text", p.text},
                            });
                        }
                    } else {
                        content_parts.push_back(nlohmann::json{
                            {"type", "input_image"},
                            {"image_url", p.image_url},
                            {"detail", p.detail},
                        });
                    }
                }
                input.push_back(nlohmann::json{
                    {"role", "user"},
                    {"content", std::move(content_parts)},
                });
            } else {
                input.push_back(nlohmann::json{
                    {"role", m.role == "assistant" ? "assistant" : "user"},
                    {"content", m.combined_text},
                });
            }
        }
        body["input"] = std::move(input);

        if (!parsed_tools.empty()) {
            nlohmann::json flat_tools = nlohmann::json::array();
            for (const auto& t : parsed_tools) {
                flat_tools.push_back(nlohmann::json{
                    {"type", "function"},
                    {"name", t.name},
                    {"description", t.description},
                    {"parameters", t.parameters},
                });
            }
            body["tools"] = std::move(flat_tools);
            body["tool_choice"] = "auto";
        }
        res.body_json = SafeJsonDump(body);
        res.ok = true;
        return res;
    }

    // OpenAI Chat Completions SSE (0) & Custom Webhook JSON (4)
    if (dialect == AiApiDialect::CustomWebhookJson) {
        res.url = trimmed_base;
    } else if (EndsWithInsensitive(trimmed_base, "/chat/completions")) {
        res.url = trimmed_base;
    } else {
        res.url = trimmed_base + "/chat/completions";
    }
    if (!api_key.empty()) res.headers.push_back({"Authorization", "Bearer " + api_key});
    nlohmann::json body = nlohmann::json::object();
    body["model"] = model;
    body["stream"] = stream;
    body["temperature"] = std::clamp(temperature, 0.0, 2.0);
    if (dialect == AiApiDialect::OpenAiChatSse && !effort.empty() && effort != "default") {
        body["reasoning_effort"] = (effort == "extra") ? "xhigh" : effort;
    }

    nlohmann::json out_msgs = nlohmann::json::array();
    if (!sys_prompt.empty()) {
        out_msgs.push_back(nlohmann::json{{"role", "system"}, {"content", sys_prompt}});
    }
    for (const auto& m : parsed_msgs) {
        if (m.role == "tool") {
            out_msgs.push_back(nlohmann::json{
                {"role", "tool"},
                {"tool_call_id", m.tool_call_id},
                {"content", m.tool_output},
            });
            continue;
        }
        if (m.role == "assistant" && !m.tool_calls.empty()) {
            nlohmann::json tc_arr = nlohmann::json::array();
            for (const auto& tc : m.tool_calls) {
                tc_arr.push_back(nlohmann::json{
                    {"id", tc.id},
                    {"type", "function"},
                    {"function", nlohmann::json{
                        {"name", tc.name},
                        {"arguments", tc.arguments_json},
                    }},
                });
            }
            nlohmann::json item = nlohmann::json::object();
            item["role"] = "assistant";
            if (TrimAscii(m.combined_text).empty()) {
                item["content"] = nullptr;
            } else {
                item["content"] = m.combined_text;
            }
            item["tool_calls"] = std::move(tc_arr);
            out_msgs.push_back(std::move(item));
            continue;
        }

        const bool has_images = m.HasImages();
        if (TrimAscii(m.combined_text).empty() && !has_images) {
            continue;
        }
        if (has_images) {
            nlohmann::json content_parts = nlohmann::json::array();
            for (const auto& p : m.parts) {
                if (!p.is_image) {
                    if (!TrimAscii(p.text).empty()) {
                        content_parts.push_back(nlohmann::json{
                            {"type", "text"},
                            {"text", p.text},
                        });
                    }
                } else {
                    content_parts.push_back(nlohmann::json{
                        {"type", "image_url"},
                        {"image_url", nlohmann::json{
                            {"url", p.image_url},
                            {"detail", p.detail},
                        }},
                    });
                }
            }
            out_msgs.push_back(nlohmann::json{
                {"role", "user"},
                {"content", std::move(content_parts)},
            });
        } else {
            out_msgs.push_back(nlohmann::json{
                {"role", m.role},
                {"content", m.combined_text},
            });
        }
    }
    body["messages"] = std::move(out_msgs);

    if (!parsed_tools.empty()) {
        nlohmann::json chat_tools = nlohmann::json::array();
        for (const auto& t : parsed_tools) {
            chat_tools.push_back(nlohmann::json{
                {"type", "function"},
                {"function", nlohmann::json{
                    {"name", t.name},
                    {"description", t.description},
                    {"parameters", t.parameters},
                }},
            });
        }
        body["tools"] = std::move(chat_tools);
        body["tool_choice"] = "auto";
    }
    if (dialect == AiApiDialect::CustomWebhookJson && !sys_prompt.empty()) {
        body["systemPrompt"] = sys_prompt;
    }
    res.body_json = SafeJsonDump(body);
    res.ok = true;
    return res;
}

} // namespace cohavora::agent_core
