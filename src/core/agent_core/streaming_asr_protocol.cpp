// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/streaming_asr_protocol.h"

#include "src/core/security/safe_log_redactor.h"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cohavora::agent_core {
namespace {

void WriteBe32(uint8_t* dst, uint32_t value) noexcept {
    dst[0] = static_cast<uint8_t>((value >> 24) & 0xFFu);
    dst[1] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    dst[2] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    dst[3] = static_cast<uint8_t>(value & 0xFFu);
}

uint32_t ReadBe32(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0]) << 24) |
           (static_cast<uint32_t>(src[1]) << 16) |
           (static_cast<uint32_t>(src[2]) << 8) |
           static_cast<uint32_t>(src[3]);
}

bool ContainsInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            const auto ca = static_cast<unsigned char>(haystack[i + j]);
            const auto cb = static_cast<unsigned char>(needle[j]);
            const auto la = (ca >= 'A' && ca <= 'Z') ? (ca - 'A' + 'a') : ca;
            const auto lb = (cb >= 'A' && cb <= 'Z') ? (cb - 'A' + 'a') : cb;
            if (la != lb) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

std::string TrimCopy(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

bool OpenAiRealtimeDisallowsServerVad(std::string_view model_id) noexcept {
    const size_t slash = model_id.rfind('/');
    const std::string_view base = (slash != std::string_view::npos) ? model_id.substr(slash + 1) : model_id;
    return ContainsInsensitive(base, "-live-transcribe") ||
           ContainsInsensitive(base, "-realtime-whisper");
}

std::vector<uint8_t> StringToBytes(std::string_view s) {
    return std::vector<uint8_t>(
        reinterpret_cast<const uint8_t*>(s.data()),
        reinterpret_cast<const uint8_t*>(s.data()) + s.size());
}

} // namespace

std::string EncodeBase64Bytes(const uint8_t* data, size_t len) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!data || len == 0) return {};
    std::string out;
    out.reserve(((len + 2u) / 3u) * 4u);
    size_t i = 0;
    while (i < len) {
        const uint32_t b0 = data[i++];
        const bool has_b1 = i < len;
        const uint32_t b1 = has_b1 ? data[i++] : 0u;
        const bool has_b2 = i < len;
        const uint32_t b2 = has_b2 ? data[i++] : 0u;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
        out.push_back(has_b1 ? kAlphabet[(triple >> 6) & 0x3Fu] : '=');
        out.push_back(has_b2 ? kAlphabet[triple & 0x3Fu] : '=');
    }
    return out;
}

std::vector<uint8_t> GzipCompressBytes(
    const uint8_t* data,
    size_t size,
    bool* ok) {
    if (ok) *ok = false;
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return {};
    }
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
    zs.avail_in = static_cast<uInt>(size);

    std::vector<uint8_t> out;
    uint8_t buf[8192];
    int ret = Z_OK;
    do {
        zs.next_out = buf;
        zs.avail_out = sizeof(buf);
        ret = deflate(&zs, Z_FINISH);
        if (ret == Z_STREAM_ERROR) {
            deflateEnd(&zs);
            return {};
        }
        const size_t produced = sizeof(buf) - zs.avail_out;
        if (produced > 0) {
            out.insert(out.end(), buf, buf + produced);
        }
    } while (zs.avail_out == 0);

    deflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        return {};
    }
    if (ok) *ok = true;
    return out;
}

std::vector<uint8_t> GzipDecompressBytes(
    const uint8_t* data,
    size_t size,
    bool* ok) {
    if (ok) *ok = false;
    if (!data || size == 0) {
        if (ok) *ok = true;
        return {};
    }
    z_stream zs{};
    if (inflateInit2(&zs, 15 + 32) != Z_OK) {
        return {};
    }
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
    zs.avail_in = static_cast<uInt>(size);

    std::vector<uint8_t> out;
    uint8_t buf[8192];
    int ret = Z_OK;
    do {
        zs.next_out = buf;
        zs.avail_out = sizeof(buf);
        ret = inflate(&zs, Z_NO_FLUSH);
        if (ret == Z_STREAM_ERROR || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR || ret == Z_NEED_DICT) {
            inflateEnd(&zs);
            return {};
        }
        const size_t produced = sizeof(buf) - zs.avail_out;
        if (produced > 0) {
            if (out.size() + produced > kMaxVolcengineDecompressBytes) {
                inflateEnd(&zs);
                return {};
            }
            out.insert(out.end(), buf, buf + produced);
        }
        if (ret == Z_BUF_ERROR || (produced == 0 && ret != Z_STREAM_END && zs.avail_in == 0)) {
            inflateEnd(&zs);
            return {};
        }
    } while (ret != Z_STREAM_END);

    inflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        return {};
    }
    if (ok) *ok = true;
    return out;
}

std::vector<uint8_t> BuildVolcengineFullClientPacket(
    std::string_view json_payload,
    int32_t sequence,
    bool use_gzip) {
    std::vector<uint8_t> body;
    if (use_gzip) {
        bool ok = false;
        body = GzipCompressBytes(
            reinterpret_cast<const uint8_t*>(json_payload.data()),
            json_payload.size(),
            &ok);
        if (!ok) use_gzip = false;
    }
    if (!use_gzip) {
        body.assign(
            reinterpret_cast<const uint8_t*>(json_payload.data()),
            reinterpret_cast<const uint8_t*>(json_payload.data()) + json_payload.size());
    }

    std::vector<uint8_t> pkt(12 + body.size());
    pkt[0] = 0x11u;
    pkt[1] = 0x11u;
    pkt[2] = static_cast<uint8_t>((0x1u << 4) | (use_gzip ? 0x1u : 0x0u));
    pkt[3] = 0x00u;
    WriteBe32(&pkt[4], static_cast<uint32_t>(sequence));
    WriteBe32(&pkt[8], static_cast<uint32_t>(body.size()));
    if (!body.empty()) {
        std::memcpy(&pkt[12], body.data(), body.size());
    }
    return pkt;
}

std::vector<uint8_t> BuildVolcengineAudioPacket(
    const uint8_t* pcm_bytes,
    size_t size,
    int32_t sequence,
    bool is_last,
    bool use_gzip) {
    std::vector<uint8_t> body;
    if (use_gzip) {
        bool ok = false;
        body = GzipCompressBytes(pcm_bytes, size, &ok);
        if (!ok) use_gzip = false;
    }
    if (!use_gzip && pcm_bytes && size > 0) {
        body.assign(pcm_bytes, pcm_bytes + size);
    }

    const uint8_t flags = is_last ? 0x03u : 0x01u;
    const uint32_t seq_mag = (sequence < 0)
        ? static_cast<uint32_t>(-static_cast<int64_t>(sequence))
        : static_cast<uint32_t>(sequence);
    const uint32_t encoded_seq = is_last ? (0u - seq_mag) : seq_mag;

    std::vector<uint8_t> pkt(12 + body.size());
    pkt[0] = 0x11u;
    pkt[1] = static_cast<uint8_t>((0x2u << 4) | flags);
    pkt[2] = static_cast<uint8_t>(use_gzip ? 0x01u : 0x00u);
    pkt[3] = 0x00u;
    WriteBe32(&pkt[4], encoded_seq);
    WriteBe32(&pkt[8], static_cast<uint32_t>(body.size()));
    if (!body.empty()) {
        std::memcpy(&pkt[12], body.data(), body.size());
    }
    return pkt;
}

VolcengineSaucServerPacket ParseVolcengineServerPacket(const uint8_t* data, size_t len) {
    VolcengineSaucServerPacket out;
    if (!data || len < 8) {
        return out;
    }
    const size_t header_bytes = static_cast<size_t>(data[0] & 0x0Fu) * 4u;
    if (header_bytes < 4 || len < header_bytes + 4u) {
        return out;
    }
    out.message_type = (data[1] >> 4) & 0x0Fu;
    out.flags = data[1] & 0x0Fu;
    out.serialization = (data[2] >> 4) & 0x0Fu;
    out.compression = data[2] & 0x0Fu;
    out.is_final_packet = (out.flags & 0x02u) != 0;

    size_t offset = header_bytes;
    if (out.message_type == 0x0Fu) {
        out.is_error = true;
        if (offset + 8 > len) return out;
        out.error_code = ReadBe32(&data[offset]);
        offset += 4;
        const uint32_t payload_len = ReadBe32(&data[offset]);
        offset += 4;
        if (payload_len > len - offset || payload_len > kMaxVolcengineDecompressBytes) {
            return out;
        }
        if (out.compression == 0x01u) {
            bool ok = false;
            const auto raw = GzipDecompressBytes(&data[offset], payload_len, &ok);
            if (!ok) return out;
            out.payload.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
        } else {
            out.payload.assign(reinterpret_cast<const char*>(&data[offset]), payload_len);
        }
        out.valid = true;
        return out;
    }

    if (out.flags == 0x01u || out.flags == 0x03u) {
        if (offset + 4 > len) return out;
        out.sequence = static_cast<int32_t>(ReadBe32(&data[offset]));
        offset += 4;
    }
    if (offset + 4 > len) return out;
    const uint32_t payload_len = ReadBe32(&data[offset]);
    offset += 4;
    if (payload_len > len - offset || payload_len > kMaxVolcengineDecompressBytes) {
        return out;
    }
    if (out.compression == 0x01u) {
        bool ok = false;
        const auto raw = GzipDecompressBytes(&data[offset], payload_len, &ok);
        if (!ok) return out;
        out.payload.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    } else {
        out.payload.assign(reinterpret_cast<const char*>(&data[offset]), payload_len);
    }
    out.valid = true;
    return out;
}

int32_t ExpectedSampleRateForProtocol(
    AsrStreamProtocol protocol,
    std::string_view model) noexcept {
    if (protocol == AsrStreamProtocol::OpenAiRealtime) return 24000;
    if (protocol == AsrStreamProtocol::DashScopeInference &&
        (ContainsInsensitive(model, "-8k") || ContainsInsensitive(model, "_8k"))) {
        return 8000;
    }
    return 16000;
}

bool BuildAsrStartFrame(
    const AsrSessionConfig& cfg,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    out_is_binary = false;
    const int32_t rate = cfg.sample_rate_override > 0
        ? cfg.sample_rate_override
        : ExpectedSampleRateForProtocol(cfg.protocol, cfg.model);

    switch (cfg.protocol) {
    case AsrStreamProtocol::OpenAiRealtime: {
        const bool server_vad = cfg.enable_server_vad && !OpenAiRealtimeDisallowsServerVad(cfg.model);
        nlohmann::json tr = nlohmann::json{{"model", cfg.model}};
        if (!cfg.language.empty() && cfg.language != "auto") tr["language"] = cfg.language;
        if (!cfg.prompt.empty()) tr["prompt"] = cfg.prompt;
        nlohmann::json session = nlohmann::json{
            {"type", "transcription"},
            {"audio", nlohmann::json{
                {"input", nlohmann::json{
                    {"format", nlohmann::json{{"type", "audio/pcm"}, {"rate", rate}}},
                    {"noise_reduction", nlohmann::json{{"type", "near_field"}}},
                    {"transcription", std::move(tr)},
                    {"turn_detection", server_vad
                        ? nlohmann::json{{"type", "server_vad"}, {"threshold", 0.5}, {"prefix_padding_ms", 300}, {"silence_duration_ms", 500}}
                        : nlohmann::json(nullptr)},
                }},
            }},
        };
        nlohmann::json msg = nlohmann::json{{"type", "session.update"}, {"session", std::move(session)}};
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::DashScopeQwen3Realtime: {
        nlohmann::json tr = nlohmann::json::object();
        if (!cfg.language.empty() && cfg.language != "auto") tr["language"] = cfg.language;
        nlohmann::json session = nlohmann::json{
            {"modalities", nlohmann::json::array({"text"})},
            {"input_audio_format", "pcm"},
            {"sample_rate", rate},
            {"input_audio_transcription", std::move(tr)},
            {"turn_detection", cfg.enable_server_vad
                ? nlohmann::json{{"type", "server_vad"}, {"threshold", 0.2}, {"silence_duration_ms", 500}}
                : nlohmann::json(nullptr)},
        };
        nlohmann::json msg = nlohmann::json{{"type", "session.update"}, {"session", std::move(session)}};
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::DashScopeInference: {
        nlohmann::json params = nlohmann::json{
            {"format", "pcm"},
            {"sample_rate", rate},
        };
        if (!ContainsInsensitive(cfg.model, "-v1")) {
            params["heartbeat"] = true;
        }
        if (!cfg.language.empty() && cfg.language != "auto") {
            params["language_hints"] = nlohmann::json::array({cfg.language});
        }
        nlohmann::json msg = nlohmann::json{
            {"header", nlohmann::json{
                {"action", "run-task"},
                {"task_id", cfg.task_id},
                {"streaming", "duplex"},
            }},
            {"payload", nlohmann::json{
                {"task_group", "audio"},
                {"task", "asr"},
                {"function", "recognition"},
                {"model", cfg.model},
                {"parameters", std::move(params)},
                {"input", nlohmann::json::object()},
            }},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::VolcengineBigModelWs: {
        out_is_binary = true;
        nlohmann::json audio = nlohmann::json{
            {"format", "pcm"},
            {"rate", rate},
            {"bits", 16},
            {"channel", 1},
        };
        if (!cfg.language.empty() && cfg.language != "auto") audio["language"] = cfg.language;
        nlohmann::json payload = nlohmann::json{
            {"user", nlohmann::json{{"uid", "cohavora"}}},
            {"audio", std::move(audio)},
            {"request", nlohmann::json{
                {"model_name", "bigmodel"},
                {"enable_itn", true},
                {"enable_punc", true},
                {"show_utterances", true},
            }},
        };
        out_bytes = BuildVolcengineFullClientPacket(payload.dump(), 1, cfg.use_gzip);
        return true;
    }
    case AsrStreamProtocol::GeminiLive: {
        nlohmann::json msg = nlohmann::json{
            {"setup", nlohmann::json{
                {"model", "models/" + cfg.model},
                {"generationConfig", nlohmann::json{{"responseModalities", nlohmann::json::array({"TEXT"})}}},
                {"inputAudioTranscription", nlohmann::json::object()},
            }},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    default:
        return false;
    }
}

bool BuildAsrAudioFrame(
    const AsrSessionConfig& cfg,
    const uint8_t* pcm_bytes,
    size_t pcm_len,
    int32_t sequence,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    if (!pcm_bytes || pcm_len == 0) return false;
    const int32_t rate = cfg.sample_rate_override > 0
        ? cfg.sample_rate_override
        : ExpectedSampleRateForProtocol(cfg.protocol, cfg.model);

    switch (cfg.protocol) {
    case AsrStreamProtocol::OpenAiRealtime:
    case AsrStreamProtocol::DashScopeQwen3Realtime: {
        out_is_binary = false;
        nlohmann::json msg = nlohmann::json{
            {"type", "input_audio_buffer.append"},
            {"audio", EncodeBase64Bytes(pcm_bytes, pcm_len)},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::VolcengineBigModelWs:
        out_is_binary = true;
        out_bytes = BuildVolcengineAudioPacket(pcm_bytes, pcm_len, sequence, false, cfg.use_gzip);
        return true;
    case AsrStreamProtocol::ElevenLabsRealtime: {
        out_is_binary = false;
        nlohmann::json msg = nlohmann::json{
            {"message_type", "input_audio_chunk"},
            {"audio_base_64", EncodeBase64Bytes(pcm_bytes, pcm_len)},
            {"commit", false},
            {"sample_rate", rate},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::GeminiLive: {
        out_is_binary = false;
        nlohmann::json msg = nlohmann::json{
            {"realtimeInput", nlohmann::json{
                {"audio", nlohmann::json{
                    {"mimeType", "audio/pcm;rate=" + std::to_string(rate)},
                    {"data", EncodeBase64Bytes(pcm_bytes, pcm_len)},
                }},
            }},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    default:
        // Raw Binary PCM16 LE (DashScopeInference, DeepgramWs, AssemblyAiV3Ws, XAiGrokStt)
        out_is_binary = true;
        out_bytes.assign(pcm_bytes, pcm_bytes + pcm_len);
        return true;
    }
}

bool BuildAsrFinishFrame(
    const AsrSessionConfig& cfg,
    int32_t final_sequence,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    out_is_binary = false;
    switch (cfg.protocol) {
    case AsrStreamProtocol::OpenAiRealtime:
        out_bytes = StringToBytes(R"({"type":"input_audio_buffer.commit"})");
        return true;
    case AsrStreamProtocol::DashScopeQwen3Realtime:
        out_bytes = StringToBytes(R"({"type":"session.finish"})");
        return true;
    case AsrStreamProtocol::DashScopeInference: {
        nlohmann::json msg = nlohmann::json{
            {"header", nlohmann::json{
                {"action", "finish-task"},
                {"task_id", cfg.task_id},
                {"streaming", "duplex"},
            }},
            {"payload", nlohmann::json{{"input", nlohmann::json::object()}}},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::VolcengineBigModelWs:
        out_is_binary = true;
        out_bytes = BuildVolcengineAudioPacket(nullptr, 0, final_sequence, true, cfg.use_gzip);
        return true;
    case AsrStreamProtocol::DeepgramWs:
        out_bytes = StringToBytes(R"({"type":"CloseStream"})");
        return true;
    case AsrStreamProtocol::AssemblyAiV3Ws:
        out_bytes = StringToBytes(R"({"type":"Terminate"})");
        return true;
    case AsrStreamProtocol::ElevenLabsRealtime: {
        const int32_t rate = cfg.sample_rate_override > 0
            ? cfg.sample_rate_override
            : ExpectedSampleRateForProtocol(cfg.protocol, cfg.model);
        nlohmann::json msg = nlohmann::json{
            {"message_type", "input_audio_chunk"},
            {"audio_base_64", ""},
            {"commit", true},
            {"sample_rate", rate},
        };
        out_bytes = StringToBytes(msg.dump());
        return true;
    }
    case AsrStreamProtocol::XAiGrokStt:
        out_bytes = StringToBytes(R"({"type":"audio.done"})");
        return true;
    case AsrStreamProtocol::GeminiLive:
        out_bytes = StringToBytes(R"({"realtimeInput":{"audioStreamEnd":true}})");
        return true;
    }
    return false;
}

AsrServerFrameEvent ParseAsrServerFrame(
    AsrStreamProtocol protocol,
    bool is_binary,
    const uint8_t* data,
    size_t len) {
    AsrServerFrameEvent ev;
    if (!data || len == 0) return ev;

    if (protocol == AsrStreamProtocol::VolcengineBigModelWs && is_binary) {
        const auto pkt = ParseVolcengineServerPacket(data, len);
        if (!pkt.valid) return ev;
        ev.valid = true;
        if (pkt.is_error) {
            ev.is_error = true;
            ev.error_code = pkt.error_code;
            ev.error_message = security::RedactLogText(pkt.payload);
            return ev;
        }
        auto j = nlohmann::json::parse(pkt.payload, nullptr, false);
        if (j.is_discarded() || !j.is_object()) return ev;
        if (j.contains("result") && j["result"].is_object()) {
            const auto& r = j["result"];
            if (r.contains("utterances") && r["utterances"].is_array() && !r["utterances"].empty()) {
                std::string combined;
                bool any_definite = false;
                for (const auto& u : r["utterances"]) {
                    if (!u.is_object()) continue;
                    if (u.contains("text") && u["text"].is_string()) {
                        combined.append(u["text"].get<std::string>());
                    }
                    if (u.contains("definite") && u["definite"].is_boolean() && u["definite"].get<bool>()) {
                        any_definite = true;
                    }
                }
                if (!combined.empty()) {
                    ev.has_transcript = true;
                    ev.text = TrimCopy(combined);
                    ev.is_final_transcript = any_definite || pkt.is_final_packet;
                }
            } else if (r.contains("text") && r["text"].is_string()) {
                const std::string t = TrimCopy(r["text"].get<std::string>());
                if (!t.empty()) {
                    ev.has_transcript = true;
                    ev.text = t;
                    ev.is_final_transcript = pkt.is_final_packet;
                }
            }
        }
        if (pkt.is_final_packet) ev.is_finished = true;
        return ev;
    }

    const std::string_view text_sv(reinterpret_cast<const char*>(data), len);
    auto j = nlohmann::json::parse(text_sv, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return ev;
    }
    ev.valid = true;

    if (protocol == AsrStreamProtocol::DashScopeInference) {
        if (j.contains("header") && j["header"].is_object()) {
            const auto& hdr = j["header"];
            const std::string event = hdr.value("event", "");
            if (event == "task-started") {
                ev.is_ready = true;
                return ev;
            }
            if (event == "task-finished") {
                ev.is_finished = true;
                return ev;
            }
            if (event == "task-failed") {
                ev.is_error = true;
                ev.error_message = security::RedactLogText(
                    hdr.value("error_message", hdr.value("error_code", "DashScope task failed")));
                return ev;
            }
            if (event == "result-generated" &&
                j.contains("payload") && j["payload"].is_object() &&
                j["payload"].contains("output") && j["payload"]["output"].is_object()) {
                const auto& output = j["payload"]["output"];
                if (output.contains("sentence") && output["sentence"].is_object()) {
                    const auto& s = output["sentence"];
                    if (s.contains("heartbeat") && s["heartbeat"].is_boolean() && s["heartbeat"].get<bool>()) {
                        ev.is_heartbeat = true;
                        return ev;
                    }
                    const std::string txt = TrimCopy(s.value("text", ""));
                    if (!txt.empty()) {
                        ev.has_transcript = true;
                        ev.text = txt;
                        if (s.contains("sentence_end") && s["sentence_end"].is_boolean()) {
                            ev.is_final_transcript = s["sentence_end"].get<bool>();
                        } else if (s.contains("end_time") && !s["end_time"].is_null()) {
                            ev.is_final_transcript = true;
                        }
                        if (s.contains("sentence_id")) {
                            ev.segment_id = "ds-" + s["sentence_id"].dump();
                        }
                    }
                }
            }
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::OpenAiRealtime ||
        protocol == AsrStreamProtocol::DashScopeQwen3Realtime) {
        const std::string type = j.value("type", "");
        if (type == "session.created" || type == "transcription_session.created" ||
            type == "session.updated") {
            ev.is_ready = true;
            return ev;
        }
        if (type == "session.finished") {
            ev.is_finished = true;
            return ev;
        }
        if (type == "error" || ContainsInsensitive(type, ".failed")) {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(
                j.contains("error") ? j["error"].dump() : type);
            return ev;
        }
        if (type == "conversation.item.input_audio_transcription.delta") {
            ev.has_transcript = true;
            ev.segment_id = j.value("item_id", "");
            ev.text = j.value("delta", "");
            ev.is_final_transcript = false;
        } else if (type == "conversation.item.input_audio_transcription.text") {
            ev.has_transcript = true;
            ev.segment_id = j.value("item_id", "");
            ev.text = j.value("text", "") + j.value("stash", "");
            ev.is_final_transcript = false;
        } else if (type == "conversation.item.input_audio_transcription.completed") {
            ev.has_transcript = true;
            ev.segment_id = j.value("item_id", "");
            ev.text = TrimCopy(j.value("transcript", ""));
            ev.is_final_transcript = true;
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::DeepgramWs) {
        const std::string type = j.value("type", "");
        if (type == "Error") {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(j.value("description", "Deepgram error"));
        } else if (type == "Results" &&
                   j.contains("channel") && j["channel"].is_object() &&
                   j["channel"].contains("alternatives") &&
                   j["channel"]["alternatives"].is_array() &&
                   !j["channel"]["alternatives"].empty()) {
            const auto& alt = j["channel"]["alternatives"][0];
            const std::string txt = TrimCopy(alt.value("transcript", ""));
            if (!txt.empty()) {
                ev.has_transcript = true;
                ev.text = txt;
                ev.is_final_transcript = j.value("is_final", false) || j.value("speech_final", false);
            }
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::AssemblyAiV3Ws) {
        const std::string type = j.value("type", "");
        if (type == "Begin") {
            ev.is_ready = true;
        } else if (type == "Termination") {
            ev.is_finished = true;
        } else if (type == "Turn") {
            const std::string txt = TrimCopy(j.value("transcript", ""));
            if (!txt.empty()) {
                ev.has_transcript = true;
                ev.text = txt;
                ev.is_final_transcript = j.value("end_of_turn", false);
            }
        } else if (type == "Error" || j.contains("error")) {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(j.value("error", "AssemblyAI error"));
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::ElevenLabsRealtime) {
        const std::string mt = j.value("message_type", "");
        if (mt == "session_started") {
            ev.is_ready = true;
        } else if (mt == "partial_transcript" || mt == "committed_transcript" ||
                   mt == "committed_transcript_with_timestamps") {
            const std::string txt = TrimCopy(j.value("text", ""));
            if (!txt.empty()) {
                ev.has_transcript = true;
                ev.text = txt;
                ev.is_final_transcript = (mt != "partial_transcript");
            }
        } else if (ContainsInsensitive(mt, "error")) {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(j.value("error", mt));
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::XAiGrokStt) {
        const std::string type = j.value("type", "");
        if (type == "transcript.created") {
            ev.is_ready = true;
        } else if (type == "transcript.done") {
            ev.is_finished = true;
        } else if (type == "transcript.partial" || type == "transcript.utterance") {
            const std::string txt = TrimCopy(j.value("text", ""));
            if (!txt.empty()) {
                ev.has_transcript = true;
                ev.text = txt;
                ev.is_final_transcript = (type == "transcript.utterance");
            }
        } else if (type == "error") {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(j.value("message", "xAI error"));
        }
        return ev;
    }

    if (protocol == AsrStreamProtocol::GeminiLive) {
        if (j.contains("setupComplete")) {
            ev.is_ready = true;
        } else if (j.contains("serverContent") && j["serverContent"].is_object()) {
            const auto& sc = j["serverContent"];
            if (sc.contains("inputTranscription") && sc["inputTranscription"].is_object()) {
                const std::string txt = TrimCopy(sc["inputTranscription"].value("text", ""));
                if (!txt.empty()) {
                    ev.has_transcript = true;
                    ev.text = txt;
                    ev.is_final_transcript = sc.value("turnComplete", false);
                }
            } else if (sc.contains("interimInputTranscription") &&
                       sc["interimInputTranscription"].is_object()) {
                const std::string txt = TrimCopy(sc["interimInputTranscription"].value("text", ""));
                if (!txt.empty()) {
                    ev.has_transcript = true;
                    ev.text = txt;
                    ev.is_final_transcript = false;
                }
            }
        } else if (j.contains("error")) {
            ev.is_error = true;
            ev.error_message = security::RedactLogText(j["error"].dump());
        }
    }
    return ev;
}

} // namespace cohavora::agent_core
