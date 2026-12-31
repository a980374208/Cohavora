// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/guild_templates.h"

#include <nlohmann/json.hpp>

namespace cohavora::guild {
namespace {

constexpr unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

} // namespace

bool IsChineseTemplateLocale(std::string_view lang_code) noexcept {
    size_t start = 0;
    while (start < lang_code.size() &&
           (lang_code[start] == ' ' || lang_code[start] == '\t')) {
        ++start;
    }
    const std::string_view s = lang_code.substr(start);
    if (s.size() < 2) {
        return false;
    }
    return ToLowerAscii(static_cast<unsigned char>(s[0])) == 'z' &&
        ToLowerAscii(static_cast<unsigned char>(s[1])) == 'h';
}

const std::vector<GuildManagementRoleSpec>& BuiltinGuildManagementRoles() {
    static const std::vector<GuildManagementRoleSpec> kRoles = {
        {
            "admin",
            "管理员",
            "Server Administrator",
            "#FF6B6B",
            kPermView | kPermSendMsg | kPermManageMsg | kPermManageTextCh |
                kPermConnectVoice | kPermSpeakVoice | kPermShareScreen |
                kPermKickVoice | kPermManageVoiceCh | kPermCreateInvite |
                kPermManageRoles | kPermAdmin,
            "拥有服务器全部管理权限，包括角色分配、文字与语音频道管理、成员移出及邀请管理。",
            "Full administrative authority across roles, text & voice channels, moderation, and invites.",
        },
        {
            "text_admin",
            "文字频道管理员",
            "Text Channel Moderator",
            "#5C8AFF",
            kPermView | kPermSendMsg | kPermManageMsg | kPermManageTextCh |
                kPermConnectVoice | kPermSpeakVoice | kPermShareScreen | kPermCreateInvite,
            "负责文字频道秩序维护，可创建/编辑文字频道、置顶与删除违规消息并生成邀请码。",
            "Manages text channels, pins announcements, deletes disruptive messages, and creates invites.",
        },
        {
            "voice_admin",
            "语音频道管理员",
            "Voice Channel Moderator",
            "#2ECC71",
            kPermView | kPermSendMsg | kPermConnectVoice | kPermSpeakVoice |
                kPermShareScreen | kPermKickVoice | kPermManageVoiceCh | kPermCreateInvite,
            "负责语音频道调度与秩序，可创建/调整语音频道容量码率并移出语音频道成员。",
            "Manages voice channel capacity/bitrate and moderates active voice participants.",
        },
        {
            "member",
            "普通成员",
            "Member",
            "#94A3B8",
            kPermView | kPermSendMsg | kPermConnectVoice | kPermSpeakVoice |
                kPermShareScreen | kPermCreateInvite,
            "标准服务器成员权限，可浏览频道、发送消息、加入语音频道发言、屏幕共享及邀请好友。",
            "Standard member permissions for viewing channels, chatting, joining voice, sharing screens, and inviting friends.",
        },
    };
    return kRoles;
}

const std::vector<GuildTemplateSpec>& BuiltinGuildTemplates() {
    static const std::vector<GuildTemplateSpec> kTemplates = {
        {
            "free",
            "自由创建",
            "Start Fresh",
            "极简空白结构，包含基础文字频道与通用语音频道，适合按需自由编排。",
            "A clean minimal server with one text channel and one voice channel to customize freely.",
            "自",
            "SF",
            "#6366F1",
            {
                {"text", "文字频道", "Text Channels", "文字频道", "text-channel", "欢迎来到服务器文字频道", "Welcome to the general text channel", 0, 0},
                {"voice", "语音频道", "Voice Channels", "语音频道", "Voice Channel", "随时进出畅聊与屏幕共享", "Drop-in voice chat and screen sharing", 0, 64},
            },
        },
        {
            "friends_play",
            "好友开黑",
            "Friends Gaming",
            "专为三五好友组队联机设计，内置综合大厅、组队开黑文字区与多间好友语音房。",
            "Built for close gaming squads with lobby chat and low-latency team voice rooms.",
            "黑",
            "FG",
            "#10B981",
            {
                {"text", "文字频道", "Text Channels", "综合大厅", "general-lobby", "好友日常吹水与战绩分享", "Daily banter and match highlights", 0, 0},
                {"text", "文字频道", "Text Channels", "组队开黑", "squad-lfg", "组队摇人、约局与语音拉人", "Squad pings and game invites", 0, 0},
                {"voice", "语音频道", "Voice Channels", "开黑 1 房", "Squad Room 1", "多人组队开黑语音", "Team squad voice chat", 0, 64},
                {"voice", "语音频道", "Voice Channels", "双人黑屋", "Duo Room", "2 人双排专属语音", "2-player duo voice room", 2, 64},
                {"voice", "语音频道", "Voice Channels", "挂机摸鱼区", "AFK Lounge", "暂离静音休息区", "Quiet lounge while away from keyboard", 0, 64},
            },
        },
        {
            "clan_guild",
            "战队公会",
            "Esports Clan & Guild",
            "面向大型游戏公会与电竞战队，配备公会公告、战术讨论、战绩墙与多编队作战语音。",
            "Structured for competitive clans and guilds with announcements, tactics, match logs, and squad voice rooms.",
            "战",
            "CG",
            "#EF4444",
            {
                {"text", "文字频道", "Text Channels", "公会公告", "announcements", "赛事通知、活动日程与公会规章", "Tournament schedules, rules, and guild notices", 0, 0},
                {"text", "文字频道", "Text Channels", "战术讨论", "tactics", "阵容配装与比赛复盘资料", "Lineups, builds, and match VOD reviews", 0, 0},
                {"text", "文字频道", "Text Channels", "战绩墙", "match-history", "精彩战绩与高光时刻归档", "Match results and highlight archive", 0, 0},
                {"voice", "语音频道", "Voice Channels", "指挥大厅", "Command Hall", "团长指挥与全团集合语音", "Main raid & scrim command channel", 0, 64},
                {"voice", "语音频道", "Voice Channels", "一队语音", "Team 1 Voice", "主力一队训练语音", "Primary competitive roster voice", 0, 64},
                {"voice", "语音频道", "Voice Channels", "二队语音", "Team 2 Voice", "主力二队训练语音", "Secondary competitive roster voice", 0, 64},
                {"voice", "语音频道", "Voice Channels", "替补休息室", "Bench Lounge", "替补待命与场下交流", "Reserve roster and sideline chat", 0, 64},
            },
        },
        {
            "community",
            "兴趣社区",
            "Interest Community",
            "适合开源社区、数码极客与多元话题圈子，分区清晰、便于沉淀精华讨论。",
            "Ideal for open-source projects, tech enthusiasts, and topic-driven communities.",
            "社",
            "IC",
            "#0EA5E9",
            {
                {"text", "文字频道", "Text Channels", "欢迎与规则", "welcome-rules", "新人必读与社区发帖指引", "Community guidelines and onboarding", 0, 0},
                {"text", "文字频道", "Text Channels", "综合广场", "general-square", "开放式日常话题讨论", "Open community discussion", 0, 0},
                {"text", "文字频道", "Text Channels", "资源分享", "resources", "项目展示、工具推荐与资料沉淀", "Project showcases, tools, and curated links", 0, 0},
                {"voice", "语音频道", "Voice Channels", "茶话会", "Tea Lounge", "随时加入的语音吹水与屏幕演示", "Casual voice hangout and live demos", 0, 64},
                {"voice", "语音频道", "Voice Channels", "放映厅", "Watch Party", "高清屏幕共享与专题分享", "Screen-share watch party and demos", 0, 64},
            },
        },
        {
            "fan_club",
            "粉丝同好",
            "Fan Club",
            "适合主播粉丝群、二次元同好与影音应援团，支持动态速递与连麦/听歌房。",
            "Designed for creator fanbases, anime/music clubs, and live hangout rooms.",
            "粉",
            "FC",
            "#EC4899",
            {
                {"text", "文字频道", "Text Channels", "动态速递", "news-feed", "开播提醒、新作资讯与活动通知", "Stream alerts, releases, and event updates", 0, 0},
                {"text", "文字频道", "Text Channels", "应援打卡", "fan-check-in", "日常应援、剧情讨论与打卡互动", "Daily fan check-ins and discussions", 0, 0},
                {"text", "文字频道", "Text Channels", "作品二创", "fan-creations", "同人绘画、剪辑与作品投递", "Fan art, edits, and creative works", 0, 0},
                {"voice", "语音频道", "Voice Channels", "直播连麦房", "Live Call-In", "连麦互动与高清屏幕共享", "Live call-in and screen-share room", 0, 64},
                {"voice", "语音频道", "Voice Channels", "听歌陪伴", "Music Lounge", "轻松连麦与听歌闲聊", "Chill voice and music lounge", 0, 64},
            },
        },
        {
            "study_hub",
            "学习自习",
            "Study & Co-working Hub",
            "专为考研考公、编程打卡与远程自习打造，配有资料库、静音自习室与讨论研讨室。",
            "Focused study and co-working spaces with shared notes, silent study rooms, and discussion lounges.",
            "学",
            "SH",
            "#8B5CF6",
            {
                {"text", "文字频道", "Text Channels", "资料库", "study-library", "学习笔记、参考书单与共享资料", "Shared study notes, guides, and references", 0, 0},
                {"text", "文字频道", "Text Channels", "每日打卡", "daily-check-in", "目标设定、学习进度与专注打卡", "Daily goals, streaks, and study logs", 0, 0},
                {"text", "文字频道", "Text Channels", "答疑互助", "qa-help", "难题互助、代码结对与经验交流", "Peer Q&A and collaborative troubleshooting", 0, 0},
                {"voice", "语音频道", "Voice Channels", "静音自习室", "Silent Study Room", "开摄像头/共享桌面专注陪伴，默认闭麦", "Quiet co-working accountability room", 0, 64},
                {"voice", "语音频道", "Voice Channels", "讨论研讨室", "Discussion Room", "白板推演、代码结对与语音讨论", "Collaborative problem solving and group study", 0, 64},
            },
        },
    };
    return kTemplates;
}

std::string BuildGuildTemplatesCatalogJson(std::string_view lang_code) {
    const bool zh = IsChineseTemplateLocale(lang_code);

    nlohmann::json roles_json = nlohmann::json::array();
    for (const auto& role : BuiltinGuildManagementRoles()) {
        roles_json.push_back({
            {"key", role.key},
            {"name", zh ? role.name_zh : role.name_en},
            {"colorHex", role.color_hex},
            {"permissions", role.permissions},
            {"description", zh ? role.description_zh : role.description_en},
        });
    }

    nlohmann::json templates_json = nlohmann::json::array();
    for (const auto& tpl : BuiltinGuildTemplates()) {
        nlohmann::json text_channels = nlohmann::json::array();
        nlohmann::json voice_channels = nlohmann::json::array();
        nlohmann::json all_channels = nlohmann::json::array();

        for (const auto& ch : tpl.channels) {
            const std::string_view ch_name = zh ? ch.name_zh : ch.name_en;
            const std::string_view ch_cat = zh ? ch.category_zh : ch.category_en;
            const std::string_view ch_topic = zh ? ch.topic_zh : ch.topic_en;
            nlohmann::json item = {
                {"kind", ch.kind},
                {"category", ch_cat},
                {"name", ch_name},
                {"topic", ch_topic},
                {"userLimit", ch.user_limit},
                {"bitrateKbps", ch.bitrate_kbps},
            };
            all_channels.push_back(item);
            if (ch.kind == "voice") {
                voice_channels.push_back(std::move(item));
            } else {
                text_channels.push_back(std::move(item));
            }
        }

        templates_json.push_back({
            {"key", tpl.key},
            {"name", zh ? tpl.name_zh : tpl.name_en},
            {"description", zh ? tpl.summary_zh : tpl.summary_en},
            {"iconText", zh ? tpl.icon_text_zh : tpl.icon_text_en},
            {"iconColor", tpl.icon_color},
            {"textChannels", std::move(text_channels)},
            {"voiceChannels", std::move(voice_channels)},
            {"channels", std::move(all_channels)},
            {"managementRoles", roles_json},
        });
    }

    nlohmann::json root = {
        {"lang", zh ? "zh" : "en"},
        {"managementRoles", std::move(roles_json)},
        {"templates", std::move(templates_json)},
    };
    return root.dump();
}

} // namespace cohavora::guild
