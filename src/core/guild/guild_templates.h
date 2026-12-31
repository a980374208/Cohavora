// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::guild {

inline constexpr int64_t kPermView = 1LL << 0;          // 1
inline constexpr int64_t kPermSendMsg = 1LL << 1;       // 2
inline constexpr int64_t kPermManageMsg = 1LL << 2;     // 4
inline constexpr int64_t kPermManageTextCh = 1LL << 3;  // 8
inline constexpr int64_t kPermConnectVoice = 1LL << 4;  // 16
inline constexpr int64_t kPermSpeakVoice = 1LL << 5;    // 32
inline constexpr int64_t kPermShareScreen = 1LL << 6;   // 64
inline constexpr int64_t kPermKickVoice = 1LL << 7;     // 128
inline constexpr int64_t kPermManageVoiceCh = 1LL << 8; // 256
inline constexpr int64_t kPermCreateInvite = 1LL << 9;  // 512
inline constexpr int64_t kPermManageRoles = 1LL << 10;          // 1024
inline constexpr int64_t kPermAdmin = 1LL << 11;                // 2048
inline constexpr int64_t kPermUploadFiles = 1LL << 12;          // 4096
inline constexpr int64_t kPermMentionEveryone = 1LL << 13;      // 8192
inline constexpr int64_t kPermAddReactions = 1LL << 14;         // 16384
inline constexpr int64_t kPermReplyPosts = 1LL << 15;           // 32768
inline constexpr int64_t kPermPassiveConnectVoice = 1LL << 16;  // 65536
inline constexpr int64_t kPermPlaySoundtrack = 1LL << 17;       // 131072
inline constexpr int64_t kPermServerDeafenMembers = 1LL << 18;  // 262144
inline constexpr int64_t kPermServerMuteMembers = 1LL << 19;    // 524288
inline constexpr int64_t kPermUseVoiceActivity = 1LL << 20;     // 1048576
inline constexpr int64_t kPermStartRecording = 1LL << 21;       // 2097152
inline constexpr int64_t kPermStartTeamUp = 1LL << 22;          // 4194304
inline constexpr int64_t kPermAll = (1LL << 23) - 1;
inline constexpr int64_t kPermExtendedMemberDefaults =
    kPermUploadFiles | kPermAddReactions | kPermReplyPosts |
    kPermPassiveConnectVoice | kPermPlaySoundtrack | kPermUseVoiceActivity |
    kPermStartRecording | kPermStartTeamUp;

struct GuildTemplateChannelPreview {
    std::string_view kind; // "text" | "voice"
    std::string_view category_zh;
    std::string_view category_en;
    std::string_view name_zh;
    std::string_view name_en;
    std::string_view topic_zh;
    std::string_view topic_en;
    int32_t user_limit = 0;
    int32_t bitrate_kbps = 64;
};

struct GuildManagementRoleSpec {
    std::string_view key; // "admin" | "text_admin" | "voice_admin" | "member"
    std::string_view name_zh;
    std::string_view name_en;
    std::string_view color_hex;
    int64_t permissions = 0;
    std::string_view description_zh;
    std::string_view description_en;
};

struct GuildTemplateSpec {
    std::string_view key;
    std::string_view name_zh;
    std::string_view name_en;
    std::string_view summary_zh;
    std::string_view summary_en;
    std::string_view icon_text_zh;
    std::string_view icon_text_en;
    std::string_view icon_color;
    std::vector<GuildTemplateChannelPreview> channels;
};

bool IsChineseTemplateLocale(std::string_view lang_code) noexcept;
const std::vector<GuildManagementRoleSpec>& BuiltinGuildManagementRoles();
const std::vector<GuildTemplateSpec>& BuiltinGuildTemplates();

// Serializes the 6 built-in guild templates and 4 canonical system role specs into UTF-8 JSON.
std::string BuildGuildTemplatesCatalogJson(std::string_view lang_code);

} // namespace cohavora::guild
