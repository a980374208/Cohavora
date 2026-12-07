// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {

inline constexpr size_t kMaxVolcengineDecompressBytes = 4u * 1024u * 1024u;

enum class AsrStreamProtocol : int32_t {
    OpenAiRealtime = 0,
    DashScopeQwen3Realtime = 1,
    DashScopeInference = 2,
    VolcengineBigModelWs = 3,
    DeepgramWs = 4,
    AssemblyAiV3Ws = 5,
    ElevenLabsRealtime = 6,
    XAiGrokStt = 7,
    GeminiLive = 8,
};

struct AsrSessionConfig {
    AsrStreamProtocol protocol = AsrStreamProtocol::OpenAiRealtime;
    std::string model;
    std::string language;
    std::string prompt;
    std::string task_id;
    std::string resource_id;
    bool enable_server_vad = true;
    bool use_gzip = true;
    int32_t sample_rate_override = 0;
};

struct VolcengineSaucServerPacket {
    bool valid = false;
    bool is_error = false;
    bool is_final_packet = false;
    uint8_t message_type = 0;
    uint8_t flags = 0;
    uint8_t serialization = 0;
    uint8_t compression = 0;
    int32_t sequence = 0;
    uint32_t error_code = 0;
    std::string payload;
};

struct AsrServerFrameEvent {
    bool valid = false;
    bool is_ready = false;
    bool is_finished = false;
    bool is_error = false;
    bool is_heartbeat = false;
    bool has_transcript = false;
    bool is_final_transcript = false;
    std::string segment_id;
    std::string text;
    std::string error_message;
    uint32_t error_code = 0;
};

// Bounded Zlib Gzip helpers (decompression strictly capped at 4 MiB against zip bombs).
std::vector<uint8_t> GzipCompressBytes(
    const uint8_t* data,
    size_t size,
    bool* ok = nullptr);
std::vector<uint8_t> GzipDecompressBytes(
    const uint8_t* data,
    size_t size,
    bool* ok = nullptr);

// Volcengine SAUC v3 binary frame builders and parser.
std::vector<uint8_t> BuildVolcengineFullClientPacket(
    std::string_view json_payload,
    int32_t sequence = 1,
    bool use_gzip = true);
std::vector<uint8_t> BuildVolcengineAudioPacket(
    const uint8_t* pcm_bytes,
    size_t size,
    int32_t sequence,
    bool is_last,
    bool use_gzip = true);
VolcengineSaucServerPacket ParseVolcengineServerPacket(
    const uint8_t* data,
    size_t len);

// Multi-vendor streaming ASR protocol helpers (pure C++ frame/codec builders).
int32_t ExpectedSampleRateForProtocol(
    AsrStreamProtocol protocol,
    std::string_view model = {}) noexcept;

bool BuildAsrStartFrame(
    const AsrSessionConfig& cfg,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes);

bool BuildAsrAudioFrame(
    const AsrSessionConfig& cfg,
    const uint8_t* pcm_bytes,
    size_t pcm_len,
    int32_t sequence,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes);

bool BuildAsrFinishFrame(
    const AsrSessionConfig& cfg,
    int32_t final_sequence,
    bool& out_is_binary,
    std::vector<uint8_t>& out_bytes);

AsrServerFrameEvent ParseAsrServerFrame(
    AsrStreamProtocol protocol,
    bool is_binary,
    const uint8_t* data,
    size_t len);

std::string EncodeBase64Bytes(const uint8_t* data, size_t len);

} // namespace cohavora::agent_core
