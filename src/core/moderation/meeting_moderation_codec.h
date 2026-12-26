// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::moderation {

inline constexpr std::string_view TopicProtobuf = "";
inline constexpr std::string_view TopicHandControl = "cohavora.control";
inline constexpr std::string_view TopicModerationJson = "cohavora.moderation";
inline constexpr size_t kMaxPayloadBytes = 16384;
inline constexpr size_t kMaxTargets = 200;

enum class NotifyMessageType : int32_t {
    Unknown = 0,
    StreamOperate = 1,
    MeetingHost = 2,
    KickOffMeeting = 3,
};

enum class KickOffReason : int32_t {
    DuplicatedLogin = 0,
    Offline = 1,
    Logout = 2,
};

struct UserStreamOperation {
    std::string user_id;
    std::optional<bool> camera_on_entry;
    std::optional<bool> microphone_on_entry;
};

struct StreamOperateData {
    std::vector<UserStreamOperation> operations;
};

struct MeetingHostData {
    std::string operator_nickname;
    std::string user_id;
    std::string host_type;
};

struct KickOffMeetingData {
    std::string user_id;
    std::string nickname;
    std::optional<int32_t> reason_code;
    std::string reason;
};

struct NotifyMeetingData {
    std::string operator_user_id;
    NotifyMessageType type = NotifyMessageType::Unknown;
    StreamOperateData stream_operate;
    MeetingHostData meeting_host;
    KickOffMeetingData kick_off;
};

struct LocalStreamOperateEvent {
    std::string operator_user_id;
    std::optional<bool> camera_on_entry;
    std::optional<bool> microphone_on_entry;
};

enum class ModerationJsonCommand : int32_t {
    MuteAll = 0,
    UnmuteAll = 1,
    MuteParticipant = 2,
    RemoveParticipant = 3,
    EndMeetingForAll = 4,
    RaiseHand = 5,
    LowerHand = 6,
    Spotlight = 7,
};

enum class ModerationRole : int32_t {
    Attendee = 0,
    CoHost = 1,
    Host = 2,
};

enum class ModerationActionKind : int32_t {
    KickOffNotify = 0,
    MeetingHostNotify = 1,
    StreamOperate = 2,
    MuteParticipant = 3,
    MuteAll = 4,
    UnmuteAll = 5,
    LowerHand = 6,
    RemoveParticipant = 7,
    EndMeetingForAll = 8,
    Spotlight = 9,
};

struct RoomAuthorityMetadata {
    bool valid = false;
    std::string meeting_id;
    std::string creator_user_id;
    std::string host_user_id;
    std::string effective_host_user_id;
    std::vector<std::string> cohost_user_ids;
    bool can_participants_enable_camera = true;
    bool can_participants_unmute_microphone = true;
    bool can_participants_share_screen = true;
    bool disable_camera_on_join = false;
    bool disable_microphone_on_join = false;
    bool lock_meeting = false;
};

struct ModerationJsonPacket {
    ModerationJsonCommand command = ModerationJsonCommand::MuteAll;
    std::string sender_identity;
    std::string target_identity;
    bool value_bool = true;
    int64_t timestamp_ms = 0;
};

// Pure wire-compatible protobuf encoders/decoders aligned with
// `openmeeting.meeting.NotifyMeetingData` in protos/openmeeting_meeting.proto.
std::optional<std::vector<uint8_t>> EncodeNotifyMeetingData(const NotifyMeetingData& msg);

std::optional<std::vector<uint8_t>> EncodeStreamOperate(
    std::string_view operator_user_id,
    const std::vector<std::string>& target_user_ids,
    std::optional<bool> camera_on_entry,
    std::optional<bool> microphone_on_entry);

std::optional<NotifyMeetingData> DecodeNotifyMeetingData(
    const uint8_t* data,
    size_t len);

std::optional<LocalStreamOperateEvent> DecodeStreamOperateForLocal(
    const uint8_t* data,
    size_t len,
    std::string_view local_user_id);

// JSON hand-raise codec for topic "cohavora.control".
std::string EncodeHandControlJson(bool raised);
std::optional<bool> DecodeHandControlJson(std::string_view raw_json);

// JSON moderation codec for topic "cohavora.moderation".
std::string_view ModerationJsonCommandToWire(ModerationJsonCommand cmd) noexcept;
std::optional<ModerationJsonCommand> ParseModerationJsonCommand(std::string_view wire) noexcept;
std::optional<std::string> EncodeModerationJson(const ModerationJsonPacket& packet);
std::optional<ModerationJsonPacket> DecodeModerationJson(
    std::string_view raw_json,
    int64_t fallback_timestamp_ms = 0);

// Canonical room metadata authority & media setting parser (supports both
// server array `"coHostUSerID": [...]` and legacy comma-separated string forms).
RoomAuthorityMetadata ParseRoomAuthorityMetadata(std::string_view room_metadata_json);
std::string SerializeRoomAuthorityMetadataJson(const RoomAuthorityMetadata& meta);

// Canonical cross-platform role resolution & moderation authorization matrix.
ModerationRole ResolveModerationRole(
    std::string_view user_id,
    std::string_view effective_host_id,
    const std::vector<std::string>& cohost_ids);

bool AuthorizeModerationAction(
    bool origin_is_server,
    std::string_view sender_identity,
    std::string_view claimed_operator_id,
    std::string_view target_identity,
    std::string_view effective_host_id,
    const std::vector<std::string>& cohost_ids,
    ModerationActionKind action);

// Evaluates whether a decoded KickOffMeetingData represents a valid server-issued
// host removal notice (either an explicit non-DuplicatedLogin reason code, or
// reasonCode omitted/nil with a non-empty human-readable reason string).
bool EvaluateServerKickOff(const KickOffMeetingData& kick) noexcept;

enum class RoomDisconnectKind : int32_t {
    Unknown = 0,
    UserLeft = 1,
    HostEnded = 2,
    RemovedByHost = 3,
    DuplicateIdentity = 4,
    NetworkLost = 5,
    AuthRevoked = 6,
    RoomClosed = 7,
};

struct RoomDisconnectClassification {
    RoomDisconnectKind kind = RoomDisconnectKind::Unknown;
    std::string kind_wire;
    std::string reason_code;
    bool should_notify_user = true;
    bool should_send_best_effort_leave = true;
};

// Decodes NotifyMeetingData protobuf into normalized JSON for JNI/NAPI callers.
std::optional<std::string> DecodeNotifyMeetingDataToJson(
    const uint8_t* data,
    size_t len,
    std::string_view local_user_id);

// Canonical cross-platform room disconnect classifier aligned with
// livekit::RoomDisconnectReason (src/core/participant.h) and livekit::ToString.
RoomDisconnectClassification ClassifyRoomDisconnect(
    int32_t raw_reason_code,
    std::string_view raw_message);

std::string SerializeRoomDisconnectClassificationJson(
    const RoomDisconnectClassification& classification);

} // namespace cohavora::moderation
