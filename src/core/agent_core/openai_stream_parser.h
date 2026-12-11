// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {

inline constexpr size_t kDefaultSseMaxBufferBytes = 2u * 1024u * 1024u;
inline constexpr size_t kDefaultSseMaxEventBytes = 2u * 1024u * 1024u;
inline constexpr size_t kMaxNonStreamingResponseBytes = 4u * 1024u * 1024u;

enum class AiApiDialect : int32_t {
    OpenAiChatSse = 0,
    OpenAiResponsesSse = 1,
    AnthropicMessagesSse = 2,
    GeminiGenerateContentSse = 3,
    CustomWebhookJson = 4,
};

struct SseEvent {
    std::string event;
    std::string data;
    std::string id;
};

// Incremental byte-level SSE framer supporting \r\n, \n, \r across chunk boundaries,
// initial UTF-8 BOM stripping, ':' comments, multi-line data joining, NUL-free id,
// and bounded event/buffer ceilings.
class SseEventFramer {
public:
    SseEventFramer(size_t max_buffer_bytes = kDefaultSseMaxBufferBytes,
                   size_t max_event_bytes = kDefaultSseMaxEventBytes) noexcept;

    bool Feed(const char* bytes,
              size_t len,
              std::vector<SseEvent>& out_events,
              std::string* out_error = nullptr);
    void Flush(std::vector<SseEvent>& out_events);
    void Reset();

private:
    void ProcessLine(std::string_view line,
                     std::vector<SseEvent>& out_events,
                     std::string* out_error,
                     bool& overflow);
    void FlushCurrentEvent(std::vector<SseEvent>& out_events);

    size_t max_buffer_bytes_ = kDefaultSseMaxBufferBytes;
    size_t max_event_bytes_ = kDefaultSseMaxEventBytes;
    std::string buffer_;
    std::string current_event_;
    std::string current_data_;
    std::string current_id_;
    bool has_data_ = false;
    bool pending_cr_ = false;
};

// Stateful <think>...</think> stream filter holding partial boundary prefixes across chunks.
class ThinkTagStreamFilter {
public:
    void Feed(std::string_view input,
              std::string& out_text,
              std::string& out_reasoning);
    void Flush(std::string& out_text,
               std::string& out_reasoning);
    void Reset();

private:
    std::string buf_;
    bool in_think_ = false;
};

struct AiToolCall {
    std::string id;
    std::string name;
    std::string arguments_json;
    std::string provider_call_id;
};

struct AiThinkingBlock {
    std::string kind; // "thinking", "redacted_thinking", "gemini_thought"
    std::string text;
    std::string signature;
};

struct AiTokenUsage {
    bool present = false;
    int64_t input_tokens = 0;
    int64_t output_tokens = 0;
    int64_t total_tokens = 0;
    int64_t reasoning_tokens = 0;
};

struct AiStreamDelta {
    std::string text_delta;
    std::string reasoning_delta;
    std::string finish_reason;
    std::string error_message;
    AiTokenUsage usage;
    std::vector<AiToolCall> tool_calls;
    std::vector<AiThinkingBlock> thinking_blocks;
    bool is_done = false;
    bool switched_to_responses = false;
    bool used_json_fallback = false;
};

// Stateful SSE + JSON fallback parser supporting OpenAI Chat, OpenAI Responses
// (including mid-stream auto-upgrade), Anthropic Messages, and Google Gemini.
class AiStreamSessionParser {
public:
    explicit AiStreamSessionParser(
        AiApiDialect dialect = AiApiDialect::OpenAiChatSse,
        std::string_view content_type = {},
        size_t max_event_bytes = kDefaultSseMaxEventBytes);

    bool FeedChunk(const char* bytes,
                   size_t len,
                   std::vector<AiStreamDelta>& out_deltas,
                   std::string* out_error = nullptr);
    void Finish(std::vector<AiStreamDelta>& out_deltas);

    [[nodiscard]] AiApiDialect EffectiveDialect() const noexcept { return dialect_; }
    [[nodiscard]] bool UsingJsonFallback() const noexcept { return reading_json_fallback_; }
    [[nodiscard]] const std::vector<AiToolCall>& AccumulatedToolCalls() const noexcept {
        return final_tool_calls_;
    }

    static bool ExtractNonStreamingJson(
        std::string_view raw_json,
        AiApiDialect dialect,
        AiStreamDelta& out_delta);

private:
    void HandleSseEvent(const SseEvent& ev, std::vector<AiStreamDelta>& out_deltas);
    void FinalizeAccumulatedToolCalls(std::vector<AiToolCall>& out);

    struct ToolCallAcc {
        int32_t index = 0;
        std::string id;
        std::string name;
        std::string arguments;
        std::string provider_call_id;
        bool has_delta = false;
    };

    struct AnthropicBlockAcc {
        int32_t index = 0;
        std::string type;
        std::string thinking_text;
        std::string signature;
        std::string redacted_data;
    };

    AiApiDialect dialect_ = AiApiDialect::OpenAiChatSse;
    SseEventFramer framer_;
    ThinkTagStreamFilter think_filter_;
    bool stream_started_ = false;
    bool reading_json_fallback_ = false;
    std::string json_fallback_buf_;
    std::vector<ToolCallAcc> tool_acc_;
    std::vector<AnthropicBlockAcc> block_acc_;
    std::vector<AiToolCall> final_tool_calls_;
    std::vector<AiThinkingBlock> final_thinking_blocks_;
    std::string latest_finish_reason_;
    AiTokenUsage latest_usage_;
    uint64_t generated_call_seq_ = 0;
};

enum class SpeechModelClass : int32_t {
    NotSpeech = 0,
    SyncMultipart = 1,
    SyncChatInputAudio = 2,
    AsyncFiletrans = 3,
    RealtimeStream = 4,
    TtsOnly = 5,
    AudioUnderstanding = 6,
};

struct ModelCapabilities {
    bool supports_reasoning = false;
    bool supports_vision = false;
    bool from_server_metadata = false;
    bool is_non_chat = false;
    SpeechModelClass speech_class = SpeechModelClass::NotSpeech;
    int64_t context_length_tokens = 0;
    std::vector<std::string> supported_efforts; // "low","medium","high","xhigh"
};

ModelCapabilities ClassifyModelCapabilities(
    std::string_view model_id,
    std::string_view base_url = {},
    std::string_view metadata_json = {});

struct BuiltChatRequest {
    bool ok = false;
    AiApiDialect dialect = AiApiDialect::OpenAiChatSse;
    std::string url;
    std::string body_json;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string error_message;
};

// Builds provider-ready JSON request body, endpoint URL, and auth headers
// from a dialect-agnostic canonical JSON spec:
// { dialect, baseUrl, apiKey, model, stream, temperature, reasoningEffort,
//   systemPrompt, messages:[...], tools:[...] }.
// Supports multimodal image content parts (image_url / input_image / data:<mime>;base64,<b64>),
// assistant tool_calls (id/call_id, function.name/name, function.arguments/arguments),
// tool result turns (role:"tool" with tool_call_id/call_id and content/output),
// and optional thinking_blocks across OpenAI Chat, OpenAI Responses, Anthropic, and Gemini.
BuiltChatRequest BuildChatRequestJson(std::string_view canonical_request_json);

} // namespace cohavora::agent_core
