// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/agent_core/followup_engine.h"
#include "src/core/agent_core/followup_stream_filter.h"
#include "src/core/agent_core/meeting_tool_specs.h"
#include "src/core/agent_core/openai_stream_parser.h"
#include "src/core/agent_core/streaming_asr_protocol.h"
#include "src/core/agent_core/ui_grounding_core.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {

using namespace cohavora::business_c;
using namespace cohavora::agent_core;

AiApiDialect ToAiDialect(int32_t raw) noexcept {
    switch (raw) {
    case COHAVORA_AI_DIALECT_OPENAI_RESPONSES_SSE:
        return AiApiDialect::OpenAiResponsesSse;
    case COHAVORA_AI_DIALECT_ANTHROPIC_MESSAGES_SSE:
        return AiApiDialect::AnthropicMessagesSse;
    case COHAVORA_AI_DIALECT_GEMINI_GENERATE_CONTENT_SSE:
        return AiApiDialect::GeminiGenerateContentSse;
    case COHAVORA_AI_DIALECT_CUSTOM_WEBHOOK_JSON:
        return AiApiDialect::CustomWebhookJson;
    case COHAVORA_AI_DIALECT_OPENAI_CHAT_SSE:
    default:
        return AiApiDialect::OpenAiChatSse;
    }
}

AsrStreamProtocol ToAsrProtocol(int32_t raw) noexcept {
    if (raw < 0 || raw > static_cast<int32_t>(AsrStreamProtocol::GeminiLive)) {
        return AsrStreamProtocol::OpenAiRealtime;
    }
    return static_cast<AsrStreamProtocol>(raw);
}

ToolPlatformProfile ToPlatformProfile(int32_t raw) noexcept {
    switch (raw) {
    case COHAVORA_TOOL_PLATFORM_DESKTOP:
        return ToolPlatformProfile::Desktop;
    case COHAVORA_TOOL_PLATFORM_MOBILE:
        return ToolPlatformProfile::Mobile;
    case COHAVORA_TOOL_PLATFORM_UNIFIED:
    default:
        return ToolPlatformProfile::Unified;
    }
}

UiGroundingPlatform ToUiGroundingPlatform(int32_t raw) noexcept {
    switch (raw) {
    case COHAVORA_UI_PLATFORM_ANDROID:
        return UiGroundingPlatform::Android;
    case COHAVORA_UI_PLATFORM_HARMONYOS:
        return UiGroundingPlatform::HarmonyOS;
    case COHAVORA_UI_PLATFORM_DESKTOP:
    default:
        return UiGroundingPlatform::Desktop;
    }
}

MeetingToolFilter ToToolFilter(const cohavora_meeting_tool_filter* filter) noexcept {
    MeetingToolFilter out;
    if (!filter) {
        return out;
    }
    out.platform = ToPlatformProfile(filter->platform);
    out.in_meeting = filter->in_meeting != 0;
    out.allow_in_meeting_tools = filter->allow_in_meeting_tools != 0;
    out.writes_enabled = filter->writes_enabled != 0;
    out.is_host = filter->is_host != 0;
    out.account_directory_allowed = filter->account_directory_allowed != 0;
    out.client_prefs_allowed = filter->client_prefs_allowed != 0;
    out.encrypted_meeting = filter->encrypted_meeting != 0;
    out.e2ee_context_authorized = filter->e2ee_context_authorized != 0;
    return out;
}

AsrSessionConfig ToAsrConfig(const cohavora_asr_session_config* cfg) {
    AsrSessionConfig out;
    out.protocol = ToAsrProtocol(cfg->protocol);
    out.sample_rate_override = cfg->sample_rate_override;
    out.enable_server_vad = cfg->enable_server_vad != 0;
    out.use_gzip = cfg->use_gzip != 0;
    out.model = SafeString(cfg->model);
    out.language = SafeString(cfg->language);
    out.prompt = SafeString(cfg->prompt);
    out.task_id = SafeString(cfg->task_id);
    out.resource_id = SafeString(cfg->resource_id);
    return out;
}

void EmitDeltaViews(const std::vector<AiStreamDelta>& deltas,
                    cohavora_ai_stream_delta_fn visitor,
                    void* user_data) {
    if (!visitor) {
        return;
    }
    for (const auto& d : deltas) {
        if (d.tool_calls.empty()) {
            cohavora_ai_stream_delta_view view{};
            view.struct_size = sizeof(view);
            view.has_usage = d.usage.present ? 1u : 0u;
            view.has_tool_call = 0u;
            view.is_done = d.is_done ? 1u : 0u;
            view.switched_to_responses = d.switched_to_responses ? 1u : 0u;
            view.input_tokens = d.usage.input_tokens;
            view.output_tokens = d.usage.output_tokens;
            view.total_tokens = d.usage.total_tokens;
            view.reasoning_tokens = d.usage.reasoning_tokens;
            view.text_delta = d.text_delta.c_str();
            view.reasoning_delta = d.reasoning_delta.c_str();
            view.finish_reason = d.finish_reason.c_str();
            view.error_message = d.error_message.c_str();
            view.tool_call_id = "";
            view.tool_call_name = "";
            view.tool_call_args_json = "";
            visitor(&view, user_data);
            continue;
        }
        for (size_t i = 0; i < d.tool_calls.size(); ++i) {
            const bool first = (i == 0);
            const auto& tc = d.tool_calls[i];
            cohavora_ai_stream_delta_view view{};
            view.struct_size = sizeof(view);
            view.has_usage = (first && d.usage.present) ? 1u : 0u;
            view.has_tool_call = 1u;
            view.is_done = (first && d.is_done) ? 1u : 0u;
            view.switched_to_responses = (first && d.switched_to_responses) ? 1u : 0u;
            if (first && d.usage.present) {
                view.input_tokens = d.usage.input_tokens;
                view.output_tokens = d.usage.output_tokens;
                view.total_tokens = d.usage.total_tokens;
                view.reasoning_tokens = d.usage.reasoning_tokens;
            }
            view.text_delta = first ? d.text_delta.c_str() : "";
            view.reasoning_delta = first ? d.reasoning_delta.c_str() : "";
            view.finish_reason = first ? d.finish_reason.c_str() : "";
            view.error_message = first ? d.error_message.c_str() : "";
            view.tool_call_id = tc.id.c_str();
            view.tool_call_name = tc.name.c_str();
            view.tool_call_args_json = tc.arguments_json.c_str();
            visitor(&view, user_data);
        }
    }
}

cohavora_business_status WriteBinaryOut(const std::vector<uint8_t>& bytes,
                                        uint8_t* out_buf,
                                        size_t out_cap,
                                        size_t* out_len) noexcept {
    if (out_len) {
        *out_len = bytes.size();
    }
    if (!out_buf || out_cap < bytes.size()) {
        return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
    }
    if (!bytes.empty()) {
        std::memcpy(out_buf, bytes.data(), bytes.size());
    }
    return COHAVORA_BIZ_STATUS_OK;
}

cohavora_business_status CopyValidationResult(const ToolCallValidationResult& res,
                                              uint8_t* out_valid,
                                              char* out_norm_buf,
                                              size_t out_norm_cap,
                                              size_t* out_norm_len,
                                              char* out_block_code_buf,
                                              size_t out_block_code_cap,
                                              char* out_err_buf,
                                              size_t out_err_cap) noexcept {
    if (out_valid) {
        *out_valid = res.valid ? 1u : 0u;
    }
    CopyStringTruncated(out_block_code_buf, out_block_code_cap, res.block_code);
    CopyStringTruncated(out_err_buf, out_err_cap, res.error_message);
    if (!res.valid) {
        if (out_norm_len) {
            *out_norm_len = 0;
        }
        if (out_norm_buf && out_norm_cap > 0) {
            out_norm_buf[0] = '\0';
        }
        return COHAVORA_BIZ_STATUS_OK;
    }
    return WriteStringBuffer(res.normalized_args_json, out_norm_buf, out_norm_cap, out_norm_len);
}

} // namespace

struct cohavora_ai_stream_parser {
    AiApiDialect initial_dialect = AiApiDialect::OpenAiChatSse;
    std::string content_type;
    AiStreamSessionParser impl;

    cohavora_ai_stream_parser(AiApiDialect dialect, std::string ct)
        : initial_dialect(dialect)
        , content_type(std::move(ct))
        , impl(dialect, content_type) {}
};

struct cohavora_followup_stream_filter {
    FollowupTagStreamFilter impl;
    std::string last_clean_out;
    bool has_cached_clean_out = false;
    std::string last_flush_json;
    bool has_cached_flush_json = false;
};

struct cohavora_followup_engine {
    FollowupEngine impl;
    std::string last_eval_json;
    bool has_cached_eval_json = false;
};

extern "C" {

COHAVORA_BUSINESS_C_API cohavora_ai_stream_parser* cohavora_ai_stream_parser_create(
    int32_t dialect,
    const char* content_type) {
    return GuardValue<cohavora_ai_stream_parser*>(nullptr, [&]() {
        return new cohavora_ai_stream_parser(
            ToAiDialect(dialect), SafeString(content_type));
    });
}

COHAVORA_BUSINESS_C_API void cohavora_ai_stream_parser_destroy(
    cohavora_ai_stream_parser* parser) {
    GuardVoid([&]() {
        delete parser;
    });
}

COHAVORA_BUSINESS_C_API void cohavora_ai_stream_parser_reset(
    cohavora_ai_stream_parser* parser) {
    GuardVoid([&]() {
        if (!parser) return;
        parser->impl = AiStreamSessionParser(parser->initial_dialect, parser->content_type);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_stream_parser_feed(
    cohavora_ai_stream_parser* parser,
    const char* bytes,
    size_t len,
    cohavora_ai_stream_delta_fn visitor,
    void* user_data,
    char* out_err_buf,
    size_t out_err_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!parser || (!bytes && len > 0)) {
            CopyStringTruncated(out_err_buf, out_err_cap, "Invalid parser or chunk buffer argument.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<AiStreamDelta> deltas;
        std::string err;
        if (!parser->impl.FeedChunk(bytes, len, deltas, &err)) {
            WriteSafeErrorSummary(out_err_buf, out_err_cap, err, "Invalid SSE stream chunk.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        CopyStringTruncated(out_err_buf, out_err_cap, "");
        EmitDeltaViews(deltas, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    }, out_err_buf, out_err_cap);
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_stream_parser_finish(
    cohavora_ai_stream_parser* parser,
    cohavora_ai_stream_delta_fn visitor,
    void* user_data) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!parser) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<AiStreamDelta> deltas;
        parser->impl.Finish(deltas);
        EmitDeltaViews(deltas, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

COHAVORA_BUSINESS_C_API int32_t cohavora_ai_stream_parser_effective_dialect(
    const cohavora_ai_stream_parser* parser) {
    return GuardValue<int32_t>(COHAVORA_AI_DIALECT_OPENAI_CHAT_SSE, [&]() -> int32_t {
        if (!parser) {
            return COHAVORA_AI_DIALECT_OPENAI_CHAT_SSE;
        }
        return static_cast<int32_t>(parser->impl.EffectiveDialect());
    });
}

COHAVORA_BUSINESS_C_API uint8_t cohavora_ai_stream_parser_using_json_fallback(
    const cohavora_ai_stream_parser* parser) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return (parser && parser->impl.UsingJsonFallback()) ? 1u : 0u;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_build_request_json(
    const char* canonical_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len,
    char* out_err_buf,
    size_t out_err_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!canonical_json) {
            CopyStringTruncated(out_err_buf, out_err_cap, "canonical_json must not be null.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const BuiltChatRequest built = BuildChatRequestJson(canonical_json);
        if (!built.ok) {
            WriteSafeErrorSummary(
                out_err_buf,
                out_err_cap,
                built.error_message,
                "Invalid canonical chat request.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        CopyStringTruncated(out_err_buf, out_err_cap, "");
        nlohmann::json headers_arr = nlohmann::json::array();
        for (const auto& kv : built.headers) {
            headers_arr.push_back(nlohmann::json{{"name", kv.first}, {"value", kv.second}});
        }
        const nlohmann::json doc{
            {"ok", true},
            {"dialect", static_cast<int32_t>(built.dialect)},
            {"url", built.url},
            {"bodyJson", built.body_json},
            {"headers", std::move(headers_arr)},
        };
        const std::string dumped =
            doc.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        return WriteStringBuffer(dumped, out_buf, out_cap, out_len);
    }, out_err_buf, out_err_cap);
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_ai_classify_model(
    const char* model_id,
    const char* base_url,
    const char* metadata_json,
    cohavora_ai_model_caps* out_caps) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!out_caps || !HasValidStructSize(out_caps)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const ModelCapabilities caps = ClassifyModelCapabilities(
            SafeStringView(model_id),
            SafeStringView(base_url),
            SafeStringView(metadata_json));
        out_caps->speech_class = static_cast<int32_t>(caps.speech_class);
        out_caps->context_length_tokens = caps.context_length_tokens;
        out_caps->supports_reasoning = caps.supports_reasoning ? 1u : 0u;
        out_caps->supports_vision = caps.supports_vision ? 1u : 0u;
        out_caps->from_server_metadata = caps.from_server_metadata ? 1u : 0u;
        out_caps->is_non_chat = caps.is_non_chat ? 1u : 0u;
        uint32_t mask = 0;
        for (const auto& effort : caps.supported_efforts) {
            if (effort == "low") mask |= COHAVORA_EFFORT_LOW;
            else if (effort == "medium") mask |= COHAVORA_EFFORT_MEDIUM;
            else if (effort == "high") mask |= COHAVORA_EFFORT_HIGH;
            else if (effort == "xhigh") mask |= COHAVORA_EFFORT_XHIGH;
        }
        out_caps->efforts_mask = mask;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_list_json(
    const cohavora_meeting_tool_filter* filter,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (filter && !HasValidStructSize(filter)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string json_str = ListMeetingToolsJson(ToToolFilter(filter));
        return WriteStringBuffer(json_str, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_validate_call(
    const char* tool_name,
    const char* arguments_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_valid,
    char* out_norm_buf,
    size_t out_norm_cap,
    size_t* out_norm_len,
    char* out_block_code_buf,
    size_t out_block_code_cap,
    char* out_err_buf,
    size_t out_err_cap) {
    if (out_valid) {
        *out_valid = 0u;
    }
    return GuardStatus([&]() -> cohavora_business_status {
        if (!tool_name || (filter && !HasValidStructSize(filter))) {
            CopyStringTruncated(out_err_buf, out_err_cap, "Invalid tool_name or filter struct.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const ToolCallValidationResult res = ValidateMeetingToolCall(
            tool_name,
            SafeStringView(arguments_json),
            ToToolFilter(filter));
        return CopyValidationResult(
            res, out_valid, out_norm_buf, out_norm_cap, out_norm_len,
            out_block_code_buf, out_block_code_cap, out_err_buf, out_err_cap);
    }, out_err_buf, out_err_cap);
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_meeting_tools_validate_raw_invocation(
    const char* invocation_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_valid,
    char* out_norm_buf,
    size_t out_norm_cap,
    size_t* out_norm_len,
    char* out_block_code_buf,
    size_t out_block_code_cap,
    char* out_err_buf,
    size_t out_err_cap) {
    if (out_valid) {
        *out_valid = 0u;
    }
    return GuardStatus([&]() -> cohavora_business_status {
        if (!invocation_json || (filter && !HasValidStructSize(filter))) {
            CopyStringTruncated(out_err_buf, out_err_cap, "Invalid invocation_json or filter struct.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const ToolCallValidationResult res = ValidateRawToolInvocationJson(
            invocation_json,
            ToToolFilter(filter));
        return CopyValidationResult(
            res, out_valid, out_norm_buf, out_norm_cap, out_norm_len,
            out_block_code_buf, out_block_code_cap, out_err_buf, out_err_cap);
    }, out_err_buf, out_err_cap);
}

COHAVORA_BUSINESS_C_API uint8_t cohavora_meeting_tools_check_e2ee_attachments(
    uint8_t in_meeting,
    uint8_t encrypted_meeting,
    uint8_t e2ee_authorized,
    uint8_t has_images,
    uint8_t has_meeting_context_chips,
    char* out_err_buf,
    size_t out_err_cap) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        std::string err;
        const bool ok = CheckE2eeAttachmentAllowed(
            in_meeting != 0,
            encrypted_meeting != 0,
            e2ee_authorized != 0,
            has_images != 0,
            has_meeting_context_chips != 0,
            &err);
        if (ok) {
            CopyStringTruncated(out_err_buf, out_err_cap, "");
        } else {
            WriteSafeErrorSummary(out_err_buf, out_err_cap, err, "Attachment blocked by E2EE policy.");
        }
        return ok ? 1u : 0u;
    }, out_err_buf, out_err_cap);
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_ui_navigation_guide(
    int32_t platform,
    const char* labels_json,
    uint8_t show_console_button,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const std::string guide = BuildUiNavigationGuidePrompt(
            ToUiGroundingPlatform(platform),
            SafeStringView(labels_json),
            show_console_button != 0);
        return WriteStringBuffer(guide, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_client_preferences_ui_details(
    int32_t platform,
    const char* raw_prefs_json,
    const char* labels_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const std::string details = BuildClientPreferencesUiDetailsJson(
            ToUiGroundingPlatform(platform),
            SafeStringView(raw_prefs_json),
            SafeStringView(labels_json));
        return WriteStringBuffer(details, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_agent_build_followup_system_prompt(
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        return WriteStringBuffer(BuildFollowupProtocolSystemPrompt(), out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_followup_stream_filter* cohavora_followup_filter_create(void) {
    return GuardValue<cohavora_followup_stream_filter*>(nullptr, []() {
        return new cohavora_followup_stream_filter();
    });
}

COHAVORA_BUSINESS_C_API void cohavora_followup_filter_destroy(
    cohavora_followup_stream_filter* filter) {
    GuardVoid([&]() {
        delete filter;
    });
}

COHAVORA_BUSINESS_C_API void cohavora_followup_filter_reset(
    cohavora_followup_stream_filter* filter) {
    GuardVoid([&]() {
        if (!filter) return;
        filter->impl.Reset();
        filter->last_clean_out.clear();
        filter->has_cached_clean_out = false;
        filter->last_flush_json.clear();
        filter->has_cached_flush_json = false;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_filter_feed(
    cohavora_followup_stream_filter* filter,
    const char* utf8_bytes,
    size_t len,
    char* out_clean_buf,
    size_t out_clean_cap,
    size_t* out_clean_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!filter || (!utf8_bytes && len > 0)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        // Support two-pass buffer sizing (FetchBusinessString retry on BUFFER_TOO_SMALL)
        // without double-feeding the stateful stream filter.
        if (!filter->has_cached_clean_out) {
            filter->last_clean_out.clear();
            filter->impl.Feed(std::string_view(utf8_bytes ? utf8_bytes : "", len), filter->last_clean_out);
            filter->has_cached_clean_out = true;
        }
        const cohavora_business_status st = WriteStringBuffer(
            filter->last_clean_out, out_clean_buf, out_clean_cap, out_clean_len);
        if (st == COHAVORA_BIZ_STATUS_OK) {
            filter->last_clean_out.clear();
            filter->has_cached_clean_out = false;
        }
        return st;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_filter_flush(
    cohavora_followup_stream_filter* filter,
    char* out_json_buf,
    size_t out_json_cap,
    size_t* out_json_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!filter) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (!filter->has_cached_flush_json) {
            std::string tail;
            FollowupParseResult parsed;
            filter->impl.Flush(tail, parsed);
            nlohmann::json obj = {
                {"cleanTail", tail},
                {"status", static_cast<int32_t>(parsed.status)},
                {"rawJson", parsed.raw_json},
            };
            filter->last_flush_json = obj.dump();
            filter->has_cached_flush_json = true;
        }
        const cohavora_business_status st = WriteStringBuffer(
            filter->last_flush_json, out_json_buf, out_json_cap, out_json_len);
        if (st == COHAVORA_BIZ_STATUS_OK) {
            filter->last_flush_json.clear();
            filter->has_cached_flush_json = false;
        }
        return st;
    });
}

COHAVORA_BUSINESS_C_API cohavora_followup_engine* cohavora_followup_engine_create(void) {
    return GuardValue<cohavora_followup_engine*>(nullptr, []() {
        return new cohavora_followup_engine();
    });
}

COHAVORA_BUSINESS_C_API void cohavora_followup_engine_destroy(
    cohavora_followup_engine* engine) {
    GuardVoid([&]() {
        delete engine;
    });
}

COHAVORA_BUSINESS_C_API void cohavora_followup_engine_clear(
    cohavora_followup_engine* engine) {
    GuardVoid([&]() {
        if (!engine) return;
        engine->impl.ClearSession();
        engine->last_eval_json.clear();
        engine->has_cached_eval_json = false;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_record_tool(
    cohavora_followup_engine* engine,
    uint64_t turn_generation,
    const char* tool_id,
    const char* args_json,
    const char* result_json) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!engine || !tool_id) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        engine->impl.RecordToolResult(
            turn_generation,
            SafeStringView(tool_id),
            SafeStringView(args_json),
            SafeStringView(result_json));
        return COHAVORA_BIZ_STATUS_OK;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_evaluate(
    cohavora_followup_engine* engine,
    const char* eval_req_json,
    const cohavora_meeting_tool_filter* filter,
    char* out_json_buf,
    size_t out_json_cap,
    size_t* out_json_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!engine || !eval_req_json) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (!engine->has_cached_eval_json) {
            engine->last_eval_json = engine->impl.EvaluateJson(
                SafeStringView(eval_req_json), ToToolFilter(filter));
            engine->has_cached_eval_json = true;
        }
        const cohavora_business_status st = WriteStringBuffer(
            engine->last_eval_json, out_json_buf, out_json_cap, out_json_len);
        if (st == COHAVORA_BIZ_STATUS_OK) {
            engine->last_eval_json.clear();
            engine->has_cached_eval_json = false;
        }
        return st;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_record_event(
    cohavora_followup_engine* engine,
    const char* item_id,
    int32_t event_kind) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!engine || !item_id) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto ev = event_kind == 1
            ? FollowupInteractionEvent::Clicked
            : (event_kind == 2 ? FollowupInteractionEvent::Completed : FollowupInteractionEvent::Shown);
        engine->impl.RecordInteraction(SafeStringView(item_id), ev);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_followup_engine_validate_click(
    cohavora_followup_engine* engine,
    const char* click_req_json,
    const cohavora_meeting_tool_filter* filter,
    uint8_t* out_allowed) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!engine || !click_req_json || !out_allowed) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const bool ok = engine->impl.ValidateClickJson(
            SafeStringView(click_req_json), ToToolFilter(filter));
        *out_allowed = ok ? 1u : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

COHAVORA_BUSINESS_C_API int32_t cohavora_asr_expected_sample_rate(
    int32_t protocol,
    const char* model) {
    return GuardValue<int32_t>(16000, [&]() -> int32_t {
        return ExpectedSampleRateForProtocol(ToAsrProtocol(protocol), SafeStringView(model));
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_start_frame(
    const cohavora_asr_session_config* cfg,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!cfg || !HasValidStructSize(cfg)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        bool is_binary = false;
        std::vector<uint8_t> frame;
        if (!BuildAsrStartFrame(ToAsrConfig(cfg), is_binary, frame)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (out_is_binary) {
            *out_is_binary = is_binary ? 1u : 0u;
        }
        return WriteBinaryOut(frame, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_audio_frame(
    const cohavora_asr_session_config* cfg,
    const uint8_t* pcm_bytes,
    size_t pcm_len,
    int32_t sequence,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!cfg || !HasValidStructSize(cfg) || (!pcm_bytes && pcm_len > 0)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        bool is_binary = false;
        std::vector<uint8_t> frame;
        if (!BuildAsrAudioFrame(ToAsrConfig(cfg), pcm_bytes, pcm_len, sequence, is_binary, frame)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (out_is_binary) {
            *out_is_binary = is_binary ? 1u : 0u;
        }
        return WriteBinaryOut(frame, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_build_finish_frame(
    const cohavora_asr_session_config* cfg,
    int32_t final_sequence,
    uint8_t* out_is_binary,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!cfg || !HasValidStructSize(cfg)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        bool is_binary = false;
        std::vector<uint8_t> frame;
        if (!BuildAsrFinishFrame(ToAsrConfig(cfg), final_sequence, is_binary, frame)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (out_is_binary) {
            *out_is_binary = is_binary ? 1u : 0u;
        }
        return WriteBinaryOut(frame, out_buf, out_cap, out_len);
    });
}

COHAVORA_BUSINESS_C_API cohavora_business_status cohavora_asr_parse_server_frame(
    int32_t protocol,
    uint8_t is_binary,
    const uint8_t* data,
    size_t len,
    cohavora_asr_server_event_fn visitor,
    void* user_data) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!data && len > 0) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const AsrServerFrameEvent ev = ParseAsrServerFrame(
            ToAsrProtocol(protocol), is_binary != 0, data, len);
        if (!ev.valid) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (visitor) {
            cohavora_asr_server_event_view view{};
            view.struct_size = sizeof(view);
            view.error_code = ev.error_code;
            view.valid = ev.valid ? 1u : 0u;
            view.is_ready = ev.is_ready ? 1u : 0u;
            view.is_finished = ev.is_finished ? 1u : 0u;
            view.is_error = ev.is_error ? 1u : 0u;
            view.is_heartbeat = ev.is_heartbeat ? 1u : 0u;
            view.has_transcript = ev.has_transcript ? 1u : 0u;
            view.is_final_transcript = ev.is_final_transcript ? 1u : 0u;
            view.segment_id = ev.segment_id.c_str();
            view.text = ev.text.c_str();
            view.error_message = ev.error_message.c_str();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    });
}

} // extern "C"
