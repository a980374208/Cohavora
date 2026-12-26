// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/moderation/meeting_moderation_codec.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <limits>
#include <string>

namespace cohavora::moderation {
namespace {

std::string TrimWhitespace(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

void WriteVarint(std::vector<uint8_t>& out, uint64_t value) {
    while (value >= 0x80u) {
        out.push_back(static_cast<uint8_t>((value & 0x7Fu) | 0x80u));
        value >>= 7;
    }
    out.push_back(static_cast<uint8_t>(value));
}

void WriteTag(std::vector<uint8_t>& out, uint32_t field, uint32_t wire) {
    WriteVarint(out, (static_cast<uint64_t>(field) << 3) | static_cast<uint64_t>(wire));
}

void WriteBoolValue(std::vector<uint8_t>& out, uint32_t field, bool value) {
    // A present, empty BoolValue means false. Omitting the wrapper means no change.
    WriteTag(out, field, 2);
    WriteVarint(out, value ? 2u : 0u);
    if (value) {
        WriteTag(out, 1, 0);
        WriteVarint(out, 1);
    }
}

void WriteInt32Varint(std::vector<uint8_t>& out, uint32_t field, int32_t value) {
    WriteTag(out, field, 0);
    // Protobuf int32 negative values are encoded as 10-byte sign-extended 64-bit varint.
    WriteVarint(out, static_cast<uint64_t>(static_cast<int64_t>(value)));
}

void WriteBytes(std::vector<uint8_t>& out, uint32_t field, const uint8_t* data, size_t len) {
    WriteTag(out, field, 2);
    WriteVarint(out, static_cast<uint64_t>(len));
    if (len > 0 && data) {
        out.insert(out.end(), data, data + len);
    }
}

void WriteString(std::vector<uint8_t>& out, uint32_t field, std::string_view value) {
    WriteBytes(out, field, reinterpret_cast<const uint8_t*>(value.data()), value.size());
}

class WireReader {
public:
    WireReader(const uint8_t* data, size_t start, size_t end) noexcept
        : data_(data), pos_(start), end_(end) {}

    [[nodiscard]] bool HasRemaining() const noexcept { return pos_ < end_; }

    bool ReadVarint(uint64_t& out) noexcept {
        uint64_t result = 0;
        unsigned shift = 0;
        while (shift < 64 && pos_ < end_) {
            const uint8_t b = data_[pos_++];
            result |= static_cast<uint64_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) {
                out = result;
                return true;
            }
            shift += 7;
        }
        return false;
    }

    bool ReadLengthDelimited(size_t& out_start, size_t& out_end) noexcept {
        uint64_t len = 0;
        if (!ReadVarint(len)) return false;
        if (len > static_cast<uint64_t>(end_ - pos_)) return false;
        out_start = pos_;
        pos_ += static_cast<size_t>(len);
        out_end = pos_;
        return true;
    }

    bool ReadString(std::string& out) {
        size_t s = 0;
        size_t e = 0;
        if (!ReadLengthDelimited(s, e)) return false;
        out.assign(reinterpret_cast<const char*>(data_ + s), e - s);
        return true;
    }

    bool Skip(uint32_t wire_type) noexcept {
        uint64_t dummy_u64 = 0;
        size_t dummy_s = 0;
        size_t dummy_e = 0;
        switch (wire_type) {
        case 0: return ReadVarint(dummy_u64);
        case 1:
            if (end_ - pos_ < 8) return false;
            pos_ += 8;
            return true;
        case 2: return ReadLengthDelimited(dummy_s, dummy_e);
        case 5:
            if (end_ - pos_ < 4) return false;
            pos_ += 4;
            return true;
        default:
            return false;
        }
    }

private:
    const uint8_t* data_ = nullptr;
    size_t pos_ = 0;
    size_t end_ = 0;
};

bool ReadBoolValue(WireReader& reader, const uint8_t* data, std::optional<bool>& value) {
    size_t start = 0, end = 0;
    if (!reader.ReadLengthDelimited(start, end)) return false;
    WireReader nested(data, start, end);
    // Singular submessages merge on repeated occurrences, as in generated protobuf.
    bool result = value.value_or(false);
    while (nested.HasRemaining()) {
        uint64_t tag = 0;
        if (!nested.ReadVarint(tag) || tag < 8 || tag > UINT32_MAX) return false;
        if (tag == 8) {
            uint64_t v = 0;
            if (!nested.ReadVarint(v)) return false;
            result = v != 0;
        } else if (!nested.Skip(static_cast<uint32_t>(tag & 7u))) {
            return false;
        }
    }
    value = result;
    return true;
}

bool DecodeStreamOperateData(const uint8_t* data, size_t start, size_t end, StreamOperateData& out) {
    WireReader reader(data, start, end);
    while (reader.HasRemaining()) {
        uint64_t tag = 0;
        if (!reader.ReadVarint(tag)) return false;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 0x7u);
        if (field == 1 && wire == 2) {
            if (out.operations.size() >= kMaxTargets) {
                return false;
            }
            size_t os = 0;
            size_t oe = 0;
            if (!reader.ReadLengthDelimited(os, oe)) return false;
            WireReader op_reader(data, os, oe);
            UserStreamOperation op;
            while (op_reader.HasRemaining()) {
                uint64_t o_tag = 0;
                if (!op_reader.ReadVarint(o_tag)) return false;
                const uint32_t o_field = static_cast<uint32_t>(o_tag >> 3);
                const uint32_t o_wire = static_cast<uint32_t>(o_tag & 0x7u);
                if (o_field == 1 && o_wire == 2) {
                    if (!op_reader.ReadString(op.user_id)) return false;
                } else if (o_field == 2 && o_wire == 2) {
                    if (!ReadBoolValue(op_reader, data, op.camera_on_entry)) return false;
                } else if (o_field == 3 && o_wire == 2) {
                    if (!ReadBoolValue(op_reader, data, op.microphone_on_entry)) return false;
                } else if (!op_reader.Skip(o_wire)) {
                    return false;
                }
            }
            out.operations.push_back(std::move(op));
        } else if (!reader.Skip(wire)) {
            return false;
        }
    }
    return true;
}

bool DecodeMeetingHostData(const uint8_t* data, size_t start, size_t end, MeetingHostData& out) {
    WireReader reader(data, start, end);
    while (reader.HasRemaining()) {
        uint64_t tag = 0;
        if (!reader.ReadVarint(tag)) return false;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 0x7u);
        if (field == 2 && wire == 2) {
            if (!reader.ReadString(out.operator_nickname)) return false;
        } else if (field == 3 && wire == 2) {
            if (!reader.ReadString(out.user_id)) return false;
        } else if (field == 4 && wire == 2) {
            if (!reader.ReadString(out.host_type)) return false;
        } else if (!reader.Skip(wire)) {
            return false;
        }
    }
    return true;
}

bool DecodeKickOffData(const uint8_t* data, size_t start, size_t end, KickOffMeetingData& out) {
    WireReader reader(data, start, end);
    while (reader.HasRemaining()) {
        uint64_t tag = 0;
        if (!reader.ReadVarint(tag)) return false;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 0x7u);
        if (field == 1 && wire == 2) {
            if (!reader.ReadString(out.user_id)) return false;
        } else if (field == 2 && wire == 2) {
            if (!reader.ReadString(out.nickname)) return false;
        } else if (field == 3 && wire == 0) {
            uint64_t v = 0;
            if (!reader.ReadVarint(v)) return false;
            out.reason_code = static_cast<int32_t>(static_cast<uint32_t>(v));
        } else if (field == 4 && wire == 2) {
            if (!reader.ReadString(out.reason)) return false;
        } else if (!reader.Skip(wire)) {
            return false;
        }
    }
    return out.reason_code.has_value() || !out.reason.empty();
}

} // namespace

std::optional<std::vector<uint8_t>> EncodeNotifyMeetingData(const NotifyMeetingData& msg) {
    std::vector<uint8_t> notify;
    const std::string op_id = TrimWhitespace(msg.operator_user_id);
    if (!op_id.empty()) {
        WriteString(notify, 1, op_id);
    }

    switch (msg.type) {
    case NotifyMessageType::StreamOperate: {
        if (msg.stream_operate.operations.size() > kMaxTargets) {
            return std::nullopt;
        }
        std::vector<uint8_t> stream_op;
        for (const auto& op : msg.stream_operate.operations) {
            std::vector<uint8_t> item;
            if (!op.user_id.empty()) {
                WriteString(item, 1, op.user_id);
            }
            if (op.camera_on_entry.has_value()) {
                WriteBoolValue(item, 2, *op.camera_on_entry);
            }
            if (op.microphone_on_entry.has_value()) {
                WriteBoolValue(item, 3, *op.microphone_on_entry);
            }
            WriteBytes(stream_op, 1, item.data(), item.size());
        }
        WriteBytes(notify, 2, stream_op.data(), stream_op.size());
        break;
    }
    case NotifyMessageType::MeetingHost: {
        std::vector<uint8_t> host_bytes;
        if (!msg.meeting_host.operator_nickname.empty()) {
            WriteString(host_bytes, 2, msg.meeting_host.operator_nickname);
        }
        if (!msg.meeting_host.user_id.empty()) {
            WriteString(host_bytes, 3, msg.meeting_host.user_id);
        }
        if (!msg.meeting_host.host_type.empty()) {
            WriteString(host_bytes, 4, msg.meeting_host.host_type);
        }
        WriteBytes(notify, 3, host_bytes.data(), host_bytes.size());
        break;
    }
    case NotifyMessageType::KickOffMeeting: {
        std::vector<uint8_t> kick_bytes;
        if (!msg.kick_off.user_id.empty()) {
            WriteString(kick_bytes, 1, msg.kick_off.user_id);
        }
        if (!msg.kick_off.nickname.empty()) {
            WriteString(kick_bytes, 2, msg.kick_off.nickname);
        }
        const auto code = msg.kick_off.reason_code;
        if (code.has_value()) {
            if (*code < 0) return std::nullopt;
            WriteInt32Varint(kick_bytes, 3, *code);
        } else if (msg.kick_off.reason.empty()) {
            return std::nullopt;
        }
        if (!msg.kick_off.reason.empty()) {
            WriteString(kick_bytes, 4, msg.kick_off.reason);
        }
        WriteBytes(notify, 4, kick_bytes.data(), kick_bytes.size());
        break;
    }
    case NotifyMessageType::Unknown:
        return std::nullopt;
    }

    if (notify.empty() || notify.size() > kMaxPayloadBytes) {
        return std::nullopt;
    }
    return notify;
}

std::optional<std::vector<uint8_t>> EncodeStreamOperate(
    std::string_view operator_user_id,
    const std::vector<std::string>& target_user_ids,
    std::optional<bool> camera_on_entry,
    std::optional<bool> microphone_on_entry) {
    if (!camera_on_entry.has_value() && !microphone_on_entry.has_value()) {
        return std::nullopt;
    }
    NotifyMeetingData msg;
    msg.operator_user_id = TrimWhitespace(operator_user_id);
    msg.type = NotifyMessageType::StreamOperate;

    for (const auto& raw_id : target_user_ids) {
        std::string uid = TrimWhitespace(raw_id);
        if (uid.empty()) continue;
        const bool duplicate = std::any_of(
            msg.stream_operate.operations.begin(),
            msg.stream_operate.operations.end(),
            [&](const UserStreamOperation& existing) { return existing.user_id == uid; });
        if (duplicate) continue;
        if (msg.stream_operate.operations.size() >= kMaxTargets) {
            return std::nullopt;
        }
        msg.stream_operate.operations.push_back(
            UserStreamOperation{std::move(uid), camera_on_entry, microphone_on_entry});
    }
    if (msg.stream_operate.operations.empty()) {
        return std::nullopt;
    }
    return EncodeNotifyMeetingData(msg);
}

std::optional<NotifyMeetingData> DecodeNotifyMeetingData(
    const uint8_t* data,
    size_t len) {
    if (!data || len == 0 || len > kMaxPayloadBytes) {
        return std::nullopt;
    }
    NotifyMeetingData out;
    WireReader reader(data, 0, len);
    while (reader.HasRemaining()) {
        uint64_t tag = 0;
        if (!reader.ReadVarint(tag)) return std::nullopt;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint32_t wire = static_cast<uint32_t>(tag & 0x7u);
        if (field == 1 && wire == 2) {
            if (!reader.ReadString(out.operator_user_id)) return std::nullopt;
        } else if (field == 2 && wire == 2) {
            size_t s = 0;
            size_t e = 0;
            if (!reader.ReadLengthDelimited(s, e)) return std::nullopt;
            out.type = NotifyMessageType::StreamOperate;
            out.meeting_host = MeetingHostData{};
            out.kick_off = KickOffMeetingData{};
            out.stream_operate.operations.clear();
            if (!DecodeStreamOperateData(data, s, e, out.stream_operate)) {
                return std::nullopt;
            }
        } else if (field == 3 && wire == 2) {
            size_t s = 0;
            size_t e = 0;
            if (!reader.ReadLengthDelimited(s, e)) return std::nullopt;
            out.type = NotifyMessageType::MeetingHost;
            out.stream_operate.operations.clear();
            out.kick_off = KickOffMeetingData{};
            out.meeting_host = MeetingHostData{};
            if (!DecodeMeetingHostData(data, s, e, out.meeting_host)) {
                return std::nullopt;
            }
        } else if (field == 4 && wire == 2) {
            size_t s = 0;
            size_t e = 0;
            if (!reader.ReadLengthDelimited(s, e)) return std::nullopt;
            out.type = NotifyMessageType::KickOffMeeting;
            out.stream_operate.operations.clear();
            out.meeting_host = MeetingHostData{};
            out.kick_off = KickOffMeetingData{};
            if (!DecodeKickOffData(data, s, e, out.kick_off)) {
                return std::nullopt;
            }
        } else if (!reader.Skip(wire)) {
            return std::nullopt;
        }
    }
    if (out.type == NotifyMessageType::Unknown) {
        return std::nullopt;
    }
    return out;
}

std::optional<LocalStreamOperateEvent> DecodeStreamOperateForLocal(
    const uint8_t* data,
    size_t len,
    std::string_view local_user_id) {
    const std::string me = TrimWhitespace(local_user_id);
    if (me.empty()) {
        return std::nullopt;
    }
    const auto parsed = DecodeNotifyMeetingData(data, len);
    if (!parsed || parsed->type != NotifyMessageType::StreamOperate) {
        return std::nullopt;
    }
    bool matched = false;
    LocalStreamOperateEvent result;
    result.operator_user_id = parsed->operator_user_id;
    for (const auto& op : parsed->stream_operate.operations) {
        if (op.user_id == me && (op.camera_on_entry.has_value() || op.microphone_on_entry.has_value())) {
            matched = true;
            if (op.camera_on_entry.has_value()) {
                result.camera_on_entry = op.camera_on_entry;
            }
            if (op.microphone_on_entry.has_value()) {
                result.microphone_on_entry = op.microphone_on_entry;
            }
        }
    }
    if (!matched) {
        return std::nullopt;
    }
    return result;
}

std::string EncodeHandControlJson(bool raised) {
    nlohmann::json obj = nlohmann::json::object();
    obj["type"] = "hand";
    obj["raised"] = raised;
    return obj.dump();
}

std::optional<bool> DecodeHandControlJson(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxPayloadBytes) {
        return std::nullopt;
    }
    auto obj = nlohmann::json::parse(raw_json, nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (!obj.contains("type") || !obj["type"].is_string() || obj["type"].get<std::string>() != "hand") {
        return std::nullopt;
    }
    if (!obj.contains("raised") || !obj["raised"].is_boolean()) {
        return std::nullopt;
    }
    return obj["raised"].get<bool>();
}

std::string_view ModerationJsonCommandToWire(ModerationJsonCommand cmd) noexcept {
    switch (cmd) {
    case ModerationJsonCommand::MuteAll: return "mute_all";
    case ModerationJsonCommand::UnmuteAll: return "unmute_all";
    case ModerationJsonCommand::MuteParticipant: return "mute_participant";
    case ModerationJsonCommand::RemoveParticipant: return "remove_participant";
    case ModerationJsonCommand::EndMeetingForAll: return "end_meeting_for_all";
    case ModerationJsonCommand::RaiseHand: return "raise_hand";
    case ModerationJsonCommand::LowerHand: return "lower_hand";
    case ModerationJsonCommand::Spotlight: return "spotlight";
    }
    return "mute_all";
}

std::optional<ModerationJsonCommand> ParseModerationJsonCommand(std::string_view wire) noexcept {
    const std::string trimmed = TrimWhitespace(wire);
    if (trimmed == "mute_all") return ModerationJsonCommand::MuteAll;
    if (trimmed == "unmute_all") return ModerationJsonCommand::UnmuteAll;
    if (trimmed == "mute_participant") return ModerationJsonCommand::MuteParticipant;
    if (trimmed == "remove_participant") return ModerationJsonCommand::RemoveParticipant;
    if (trimmed == "end_meeting_for_all") return ModerationJsonCommand::EndMeetingForAll;
    if (trimmed == "raise_hand") return ModerationJsonCommand::RaiseHand;
    if (trimmed == "lower_hand") return ModerationJsonCommand::LowerHand;
    if (trimmed == "spotlight") return ModerationJsonCommand::Spotlight;
    return std::nullopt;
}

std::optional<std::string> EncodeModerationJson(const ModerationJsonPacket& packet) {
    nlohmann::json obj = nlohmann::json::object();
    obj["command"] = ModerationJsonCommandToWire(packet.command);
    obj["senderIdentity"] = packet.sender_identity;
    obj["targetIdentity"] = packet.target_identity;
    obj["valueBool"] = packet.value_bool;
    obj["timestampMs"] = packet.timestamp_ms;
    std::string serialized = obj.dump();
    if (serialized.size() > kMaxPayloadBytes) {
        return std::nullopt;
    }
    return serialized;
}

std::optional<ModerationJsonPacket> DecodeModerationJson(
    std::string_view raw_json,
    int64_t fallback_timestamp_ms) {
    if (raw_json.empty() || raw_json.size() > kMaxPayloadBytes) {
        return std::nullopt;
    }
    auto obj = nlohmann::json::parse(raw_json, nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (!obj.contains("command") || !obj["command"].is_string()) {
        return std::nullopt;
    }
    const auto cmd = ParseModerationJsonCommand(obj["command"].get<std::string>());
    if (!cmd) {
        return std::nullopt;
    }
    ModerationJsonPacket out;
    out.command = *cmd;
    if (obj.contains("senderIdentity") && obj["senderIdentity"].is_string()) {
        out.sender_identity = obj["senderIdentity"].get<std::string>();
    }
    if (obj.contains("targetIdentity") && obj["targetIdentity"].is_string()) {
        out.target_identity = obj["targetIdentity"].get<std::string>();
    }
    if (obj.contains("valueBool") && obj["valueBool"].is_boolean()) {
        out.value_bool = obj["valueBool"].get<bool>();
    } else {
        out.value_bool = true;
    }
    out.timestamp_ms = fallback_timestamp_ms;
    if (obj.contains("timestampMs") && obj["timestampMs"].is_number()) {
        if (obj["timestampMs"].is_number_integer()) {
            out.timestamp_ms = obj["timestampMs"].get<int64_t>();
        } else if (obj["timestampMs"].is_number_unsigned()) {
            const uint64_t u = obj["timestampMs"].get<uint64_t>();
            if (u <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())) {
                out.timestamp_ms = static_cast<int64_t>(u);
            }
        }
    }
    return out;
}

namespace {

constexpr size_t kMaxRoomAuthorityMetadataBytes = 65536;

void AppendCoHostIdsFromValue(
    const nlohmann::json& value,
    std::vector<std::string>& out) {
    auto push_unique = [&out](std::string_view raw) {
        std::string trimmed = TrimWhitespace(raw);
        if (trimmed.empty()) return;
        if (std::find(out.begin(), out.end(), trimmed) == out.end()) {
            out.push_back(std::move(trimmed));
        }
    };
    if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_string()) {
                push_unique(item.get<std::string>());
            }
        }
        return;
    }
    if (value.is_string()) {
        const std::string raw = value.get<std::string>();
        size_t start = 0;
        while (start <= raw.size()) {
            size_t delim = raw.find_first_of(",;", start);
            if (delim == std::string::npos) {
                delim = raw.size();
            }
            push_unique(std::string_view(raw).substr(start, delim - start));
            if (delim == raw.size()) break;
            start = delim + 1;
        }
    }
}

void ExtractCoHostIdsFromObject(
    const nlohmann::json& obj,
    std::vector<std::string>& out) {
    if (!obj.is_object()) return;
    static constexpr const char* kKeys[] = {
        "coHostUSerID",
        "coHostUserID",
        "coHostUserIDs",
        "cohostUserIds",
        "coHostUserIds",
    };
    for (const char* key : kKeys) {
        auto it = obj.find(key);
        if (it != obj.end()) {
            AppendCoHostIdsFromValue(*it, out);
        }
    }
}

std::string ReadStringField(const nlohmann::json& obj, const char* key) {
    if (!obj.is_object()) return {};
    auto it = obj.find(key);
    if (it != obj.end() && it->is_string()) {
        return TrimWhitespace(it->get<std::string>());
    }
    return {};
}

bool ReadBoolField(const nlohmann::json& obj, const char* key, bool default_value) {
    if (!obj.is_object()) return default_value;
    auto it = obj.find(key);
    if (it != obj.end() && it->is_boolean()) {
        return it->get<bool>();
    }
    return default_value;
}

} // namespace

RoomAuthorityMetadata ParseRoomAuthorityMetadata(std::string_view room_metadata_json) {
    RoomAuthorityMetadata out;
    if (room_metadata_json.empty() || room_metadata_json.size() > kMaxRoomAuthorityMetadataBytes) {
        return out;
    }
    auto root = nlohmann::json::parse(room_metadata_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return out;
    }

    bool recognized = false;
    const nlohmann::json* detail_obj = nullptr;
    if (auto it = root.find("detail"); it != root.end() && it->is_object()) {
        detail_obj = &(*it);
        recognized = true;
    }

    if (detail_obj) {
        if (auto info_it = detail_obj->find("info"); info_it != detail_obj->end() && info_it->is_object()) {
            if (auto sys_it = info_it->find("systemGenerated"); sys_it != info_it->end() && sys_it->is_object()) {
                out.meeting_id = ReadStringField(*sys_it, "meetingID");
                out.creator_user_id = ReadStringField(*sys_it, "creatorUserID");
            }
            if (auto cd_it = info_it->find("creatorDefinedMeeting"); cd_it != info_it->end() && cd_it->is_object()) {
                out.host_user_id = ReadStringField(*cd_it, "hostUserID");
                ExtractCoHostIdsFromObject(*cd_it, out.cohost_user_ids);
            }
            ExtractCoHostIdsFromObject(*info_it, out.cohost_user_ids);
        }
        if (auto set_it = detail_obj->find("setting"); set_it != detail_obj->end() && set_it->is_object()) {
            out.can_participants_enable_camera =
                ReadBoolField(*set_it, "canParticipantsEnableCamera", true);
            out.can_participants_unmute_microphone =
                ReadBoolField(*set_it, "canParticipantsUnmuteMicrophone", true);
            out.can_participants_share_screen =
                ReadBoolField(*set_it, "canParticipantsShareScreen", true);
            out.disable_camera_on_join =
                ReadBoolField(*set_it, "disableCameraOnJoin", false);
            out.disable_microphone_on_join =
                ReadBoolField(*set_it, "disableMicrophoneOnJoin", false);
            out.lock_meeting =
                ReadBoolField(*set_it, "lockMeeting", false);
        }
    }

    // Legacy / flat metadata fallback fields.
    if (out.host_user_id.empty()) {
        out.host_user_id = ReadStringField(root, "hostUserID");
        if (out.host_user_id.empty()) {
            out.host_user_id = ReadStringField(root, "hostUserId");
        }
    }
    if (out.creator_user_id.empty()) {
        out.creator_user_id = ReadStringField(root, "creatorUserID");
        if (out.creator_user_id.empty()) {
            out.creator_user_id = ReadStringField(root, "creatorUserId");
        }
    }
    ExtractCoHostIdsFromObject(root, out.cohost_user_ids);

    out.effective_host_user_id = !out.host_user_id.empty()
        ? out.host_user_id
        : out.creator_user_id;

    if (!out.effective_host_user_id.empty()) {
        out.cohost_user_ids.erase(
            std::remove(out.cohost_user_ids.begin(), out.cohost_user_ids.end(), out.effective_host_user_id),
            out.cohost_user_ids.end());
    }

    out.valid = recognized || !out.effective_host_user_id.empty() || !out.cohost_user_ids.empty();
    return out;
}

std::string SerializeRoomAuthorityMetadataJson(const RoomAuthorityMetadata& meta) {
    nlohmann::json obj = {
        {"valid", meta.valid},
        {"meetingId", meta.meeting_id},
        {"creatorUserId", meta.creator_user_id},
        {"hostUserId", meta.host_user_id},
        {"effectiveHostUserId", meta.effective_host_user_id},
        {"coHostUserIds", meta.cohost_user_ids},
        {"canParticipantsEnableCamera", meta.can_participants_enable_camera},
        {"canParticipantsUnmuteMicrophone", meta.can_participants_unmute_microphone},
        {"canParticipantsShareScreen", meta.can_participants_share_screen},
        {"disableCameraOnJoin", meta.disable_camera_on_join},
        {"disableMicrophoneOnJoin", meta.disable_microphone_on_join},
        {"lockMeeting", meta.lock_meeting},
    };
    return obj.dump();
}

ModerationRole ResolveModerationRole(
    std::string_view user_id,
    std::string_view effective_host_id,
    const std::vector<std::string>& cohost_ids) {
    const std::string clean_user = TrimWhitespace(user_id);
    if (clean_user.empty()) {
        return ModerationRole::Attendee;
    }
    const std::string clean_host = TrimWhitespace(effective_host_id);
    if (!clean_host.empty() && clean_user == clean_host) {
        return ModerationRole::Host;
    }
    for (const auto& cid : cohost_ids) {
        if (TrimWhitespace(cid) == clean_user) {
            return ModerationRole::CoHost;
        }
    }
    return ModerationRole::Attendee;
}

bool AuthorizeModerationAction(
    bool origin_is_server,
    std::string_view sender_identity,
    std::string_view claimed_operator_id,
    std::string_view target_identity,
    std::string_view effective_host_id,
    const std::vector<std::string>& cohost_ids,
    ModerationActionKind action) {
    // KickOffMeetingData and MeetingHostData protobuf notices are strictly server-only.
    if (action == ModerationActionKind::KickOffNotify ||
        action == ModerationActionKind::MeetingHostNotify) {
        return origin_is_server;
    }

    if (origin_is_server) {
        return true;
    }

    const std::string sender = TrimWhitespace(sender_identity);
    if (sender.empty()) {
        return false;
    }
    const std::string claimed = TrimWhitespace(claimed_operator_id);
    if (!claimed.empty() && claimed != sender) {
        return false;
    }

    const std::string target = TrimWhitespace(target_identity);
    const ModerationRole sender_role = ResolveModerationRole(sender, effective_host_id, cohost_ids);
    const ModerationRole target_role = target.empty()
        ? ModerationRole::Attendee
        : ResolveModerationRole(target, effective_host_id, cohost_ids);

    switch (action) {
    case ModerationActionKind::EndMeetingForAll:
        return sender_role == ModerationRole::Host;
    case ModerationActionKind::Spotlight:
    case ModerationActionKind::UnmuteAll:
        return sender_role == ModerationRole::Host || sender_role == ModerationRole::CoHost;
    case ModerationActionKind::LowerHand:
        if (!target.empty() && target == sender) {
            return true;
        }
        if (target.empty()) {
            return sender_role == ModerationRole::Host || sender_role == ModerationRole::CoHost;
        }
        if (target_role == ModerationRole::Host) {
            return false;
        }
        if (sender_role == ModerationRole::Host) {
            return true;
        }
        if (sender_role == ModerationRole::CoHost) {
            return target_role == ModerationRole::Attendee;
        }
        return false;
    case ModerationActionKind::StreamOperate:
    case ModerationActionKind::MuteParticipant:
    case ModerationActionKind::MuteAll:
    case ModerationActionKind::RemoveParticipant:
        if (target.empty()) {
            return false;
        }
        if (target_role == ModerationRole::Host) {
            return false;
        }
        if (sender_role == ModerationRole::Host) {
            return true;
        }
        if (sender_role == ModerationRole::CoHost) {
            return target_role == ModerationRole::Attendee;
        }
        return false;
    case ModerationActionKind::KickOffNotify:
    case ModerationActionKind::MeetingHostNotify:
        return false;
    }
    return false;
}

bool EvaluateServerKickOff(const KickOffMeetingData& kick) noexcept {
    if (kick.reason_code.has_value()) {
        return *kick.reason_code != static_cast<int32_t>(KickOffReason::DuplicatedLogin);
    }
    return !kick.reason.empty();
}

std::optional<std::string> DecodeNotifyMeetingDataToJson(
    const uint8_t* data,
    size_t len,
    std::string_view local_user_id) {
    const auto parsed = DecodeNotifyMeetingData(data, len);
    if (!parsed) {
        return std::nullopt;
    }
    const std::string me = TrimWhitespace(local_user_id);
    nlohmann::json obj = {
        {"operatorUserId", parsed->operator_user_id},
    };
    switch (parsed->type) {
    case NotifyMessageType::StreamOperate: {
        bool matched = false;
        std::optional<bool> cam;
        std::optional<bool> mic;
        if (!me.empty()) {
            for (const auto& op : parsed->stream_operate.operations) {
                if (op.user_id == me && (op.camera_on_entry.has_value() || op.microphone_on_entry.has_value())) {
                    matched = true;
                    if (op.camera_on_entry.has_value()) cam = op.camera_on_entry;
                    if (op.microphone_on_entry.has_value()) mic = op.microphone_on_entry;
                }
            }
        }
        obj["type"] = "streamOperate";
        obj["matchedLocal"] = matched;
        obj["hasCameraOnEntry"] = cam.has_value();
        obj["cameraOnEntry"] = cam.value_or(false);
        obj["hasMicrophoneOnEntry"] = mic.has_value();
        obj["microphoneOnEntry"] = mic.value_or(false);
        return obj.dump();
    }
    case NotifyMessageType::MeetingHost: {
        obj["type"] = "meetingHost";
        obj["operatorNickname"] = parsed->meeting_host.operator_nickname;
        obj["userId"] = parsed->meeting_host.user_id;
        obj["hostType"] = parsed->meeting_host.host_type;
        return obj.dump();
    }
    case NotifyMessageType::KickOffMeeting: {
        if (!parsed->kick_off.reason_code.has_value() && parsed->kick_off.reason.empty()) {
            return std::nullopt;
        }
        obj["type"] = "kickOff";
        obj["userId"] = parsed->kick_off.user_id;
        obj["nickname"] = parsed->kick_off.nickname;
        obj["hasReasonCode"] = parsed->kick_off.reason_code.has_value();
        if (parsed->kick_off.reason_code.has_value()) {
            obj["reasonCode"] = *parsed->kick_off.reason_code;
        }
        obj["reason"] = parsed->kick_off.reason;
        return obj.dump();
    }
    default:
        return std::nullopt;
    }
}

namespace {

std::string NormalizeDisconnectToken(std::string_view raw) {
    const std::string trimmed = TrimWhitespace(raw);
    std::string out;
    out.reserve(trimmed.size());
    bool prev_sep = false;
    for (unsigned char ch : trimmed) {
        if (ch == '-' || std::isspace(ch) != 0) {
            if (!prev_sep) {
                out.push_back('_');
                prev_sep = true;
            }
        } else {
            out.push_back(static_cast<char>(std::toupper(ch)));
            prev_sep = false;
        }
    }
    return out;
}

std::string LowercaseAscii(std::string_view raw) {
    const std::string trimmed = TrimWhitespace(raw);
    std::string out;
    out.reserve(trimmed.size());
    for (unsigned char ch : trimmed) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

RoomDisconnectClassification MakeDisconnectResult(
    RoomDisconnectKind kind,
    const char* kind_wire,
    const char* reason_code,
    bool should_notify_user,
    bool should_send_best_effort_leave) {
    RoomDisconnectClassification res;
    res.kind = kind;
    res.kind_wire = kind_wire;
    res.reason_code = reason_code;
    res.should_notify_user = should_notify_user;
    res.should_send_best_effort_leave = should_send_best_effort_leave;
    return res;
}

} // namespace

RoomDisconnectClassification ClassifyRoomDisconnect(
    int32_t raw_reason_code,
    std::string_view raw_message) {
    const std::string normalized = NormalizeDisconnectToken(raw_message);

    // 1. Exact livekit::ToString(RoomDisconnectReason) markers take precedence.
    if (normalized == "USER_LEAVE" || normalized == "USER_LEFT" || normalized == "CLIENT_INITIATED") {
        return MakeDisconnectResult(RoomDisconnectKind::UserLeft, "user_left", "USER_LEAVE", false, false);
    }
    if (normalized == "NETWORK_ERROR") {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "NETWORK_ERROR", true, true);
    }
    if (normalized == "SERVER_SHUTDOWN") {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "SERVER_SHUTDOWN", true, true);
    }
    if (normalized == "SIGNAL_CLOSE") {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "SIGNAL_CLOSE", true, true);
    }
    if (normalized == "CONNECTION_TIMEOUT") {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "CONNECTION_TIMEOUT", true, true);
    }
    if (normalized == "MEDIA_FAILURE") {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "MEDIA_FAILURE", true, true);
    }
    if (normalized == "DUPLICATE_IDENTITY") {
        return MakeDisconnectResult(RoomDisconnectKind::DuplicateIdentity, "duplicate_identity", "DUPLICATE_IDENTITY", true, false);
    }
    if (normalized == "PARTICIPANT_REMOVED" || normalized == "REMOVED_BY_HOST") {
        return MakeDisconnectResult(RoomDisconnectKind::RemovedByHost, "removed_by_host", "PARTICIPANT_REMOVED", true, true);
    }
    if (normalized == "ROOM_DELETED") {
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_DELETED", true, true);
    }
    if (normalized == "ROOM_CLOSED") {
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_CLOSED", true, true);
    }
    if (normalized == "HOST_ENDED") {
        return MakeDisconnectResult(RoomDisconnectKind::HostEnded, "host_ended", "HOST_ENDED", true, true);
    }
    if (normalized == "AUTH_REVOKED") {
        return MakeDisconnectResult(RoomDisconnectKind::AuthRevoked, "auth_revoked", "AUTH_REVOKED", true, true);
    }

    // 2. Numeric fallback strictly aligned with livekit::RoomDisconnectReason (src/core/participant.h):
    //    Unknown=0, UserLeave=1, NetworkError=2, ServerShutdown=3,
    //    DuplicateIdentity=4, ParticipantRemoved=5, RoomDeleted=6, RoomClosed=7,
    //    SignalClose=11, ConnectionTimeout=15, MediaFailure=16.
    switch (raw_reason_code) {
    case 1:
        return MakeDisconnectResult(RoomDisconnectKind::UserLeft, "user_left", "USER_LEAVE", false, false);
    case 2:
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "NETWORK_ERROR", true, true);
    case 3:
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "SERVER_SHUTDOWN", true, true);
    case 4:
        return MakeDisconnectResult(RoomDisconnectKind::DuplicateIdentity, "duplicate_identity", "DUPLICATE_IDENTITY", true, false);
    case 5:
        return MakeDisconnectResult(RoomDisconnectKind::RemovedByHost, "removed_by_host", "PARTICIPANT_REMOVED", true, true);
    case 6:
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_DELETED", true, true);
    case 7:
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_CLOSED", true, true);
    case 11:
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "SIGNAL_CLOSE", true, true);
    case 15:
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "CONNECTION_TIMEOUT", true, true);
    case 16:
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "MEDIA_FAILURE", true, true);
    default:
        break;
    }

    // 3. Free-form detail fallback (e.g., onError with raw_reason_code == 0).
    const std::string lower = LowercaseAscii(raw_message);
    if (lower.find("user_leave") != std::string::npos ||
        lower.find("user_left") != std::string::npos ||
        lower.find("client_initiated") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::UserLeft, "user_left", "USER_LEAVE", false, false);
    }
    if (lower.find("duplicate") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::DuplicateIdentity, "duplicate_identity", "DUPLICATE_IDENTITY", true, false);
    }
    if (lower.find("removed") != std::string::npos || lower.find("kicked") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::RemovedByHost, "removed_by_host", "PARTICIPANT_REMOVED", true, true);
    }
    if (lower.find("room_deleted") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_DELETED", true, true);
    }
    if (lower.find("room_closed") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::RoomClosed, "room_closed", "ROOM_CLOSED", true, true);
    }
    if (lower.find("host_ended") != std::string::npos || lower.find("ended by host") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::HostEnded, "host_ended", "HOST_ENDED", true, true);
    }
    if (lower.find("token") != std::string::npos ||
        lower.find("unauthorized") != std::string::npos ||
        lower.find("401") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::AuthRevoked, "auth_revoked", "AUTH_REVOKED", true, true);
    }
    if (lower.find("server_shutdown") != std::string::npos ||
        lower.find("network") != std::string::npos ||
        lower.find("ice") != std::string::npos ||
        lower.find("timeout") != std::string::npos ||
        lower.find("signal_close") != std::string::npos ||
        lower.find("media_failure") != std::string::npos) {
        return MakeDisconnectResult(RoomDisconnectKind::NetworkLost, "network_lost", "NETWORK_ERROR", true, true);
    }

    return MakeDisconnectResult(RoomDisconnectKind::Unknown, "unknown", "UNKNOWN", true, true);
}

std::string SerializeRoomDisconnectClassificationJson(
    const RoomDisconnectClassification& classification) {
    nlohmann::json obj = {
        {"kind", classification.kind_wire},
        {"kindCode", static_cast<int32_t>(classification.kind)},
        {"reasonCode", classification.reason_code},
        {"shouldNotifyUser", classification.should_notify_user},
        {"shouldSendBestEffortLeave", classification.should_send_best_effort_leave},
    };
    return obj.dump();
}

} // namespace cohavora::moderation
