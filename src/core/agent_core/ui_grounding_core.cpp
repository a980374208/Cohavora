// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/ui_grounding_core.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {
namespace {

using Json = nlohmann::json;

struct ChoiceEntry {
    const char* param_value;
    const char* label_key;
    const char* default_label;
    bool fixed_literal = false;
};

constexpr std::array<ChoiceEntry, 4> kDesktopThemeChoices{{
    {"system", "System", "System", false},
    {"light", "Light", "Light", false},
    {"dark", "Dark", "Dark", false},
    {"teal", "Teal", "Teal", false},
}};

constexpr std::array<ChoiceEntry, 3> kDesktopLanguageChoices{{
    {"system", "Follow system", "Follow system", false},
    {"zh_CN", "Simplified Chinese", "Simplified Chinese", false},
    {"en_US", "English", "English", false},
}};

constexpr std::array<ChoiceEntry, 3> kNameDisplayChoices{{
    {"auto", "Auto (default)", "Auto (default)", false},
    {"always", "Always show", "Always show", false},
    {"on_hover", "Show on hover", "Show on hover", false},
}};

constexpr std::array<ChoiceEntry, 3> kDesktopMirrorChoices{{
    {"off", "Disabled", "Disabled", false},
    {"local_only", "Mirror only my preview", "Mirror only my preview", false},
    {"local_and_remote", "Mirror for all participants", "Mirror for all participants", false},
}};

constexpr std::array<ChoiceEntry, 4> kReceiveMatchChoices{{
    {"auto", "Auto (follow layout)", "Auto (follow layout)", false},
    {"up", "Match up (prefer clarity)", "Match up (prefer clarity)", false},
    {"down", "Match down (save bandwidth)", "Match down (save bandwidth)", false},
    {"nearest", "Nearest resolution", "Nearest resolution", false},
}};

constexpr std::array<ChoiceEntry, 6> kDesktopVideoEncoderChoices{{
    {"auto", "Auto (prefer hardware)", "Auto (prefer hardware)", false},
    {"software", "Software", "Software", false},
    {"nvenc", "NVIDIA NVENC", "NVIDIA NVENC", true},
    {"qsv", "Intel QSV", "Intel QSV", true},
    {"amf", "AMD AMF", "AMD AMF", true},
    {"vaapi", "VAAPI", "VAAPI", true},
}};

constexpr std::array<ChoiceEntry, 6> kDesktopVideoCodecChoices{{
    {"auto", "Auto (prefer hardware H.264)", "Auto (prefer hardware H.264)", false},
    {"vp8", "VP8", "VP8", true},
    {"h264", "H.264", "H.264", true},
    {"vp9", "VP9", "VP9", true},
    {"av1", "AV1", "AV1", true},
    {"h265", "H.265", "H.265", true},
}};

constexpr std::array<ChoiceEntry, 6> kDesktopScreenShareResChoices{{
    {"auto", "Auto (up to 2K)", "Auto (up to 2K)", false},
    {"720p", "720p", "720p", false},
    {"1080p", "1080p", "1080p", false},
    {"1440p", "1440p (2K)", "1440p (2K)", false},
    {"2160p", "2160p (4K)", "2160p (4K)", false},
    {"native", "Native (up to 4K)", "Native (up to 4K)", false},
}};

constexpr std::array<ChoiceEntry, 3> kScreenSharePresentationModeChoices{{
    {"smart", "Smart (Minimize on Shared Monitor)", "Smart (Minimize on Shared Monitor)", false},
    {"floating", "Always Minimize & Float Controls", "Always Minimize & Float Controls", false},
    {"keep", "Keep Main Window", "Keep Main Window", false},
}};

constexpr std::array<ChoiceEntry, 3> kScreenShareFloatingVideoModeChoices{{
    {"thumbnail", "Thumbnail Strip", "Thumbnail Strip", false},
    {"speaker", "Active Speaker Only", "Active Speaker Only", false},
    {"hidden", "Hidden", "Hidden", false},
}};

constexpr std::array<ChoiceEntry, 3> kMobileThemeChoices{{
    {"obsidian", "theme.obsidian", "Obsidian", false},
    {"teal", "theme.teal", "Teal", false},
    {"business_light", "theme.business_light", "Business Light", false},
}};

constexpr std::array<ChoiceEntry, 3> kAndroidCodecChoices{{
    {"h264", "android.codec.h264", "MediaCodec H.264 Hardware First", false},
    {"h265", "android.codec.h265", "HEVC (H.265) Power-Saving First", false},
    {"av1", "android.codec.av1", "AV1 / Software Self-Healing Fallback", false},
}};

constexpr std::array<ChoiceEntry, 4> kAndroidAudioRouteChoices{{
    {"system", "audio_route.system", "Follow system", false},
    {"speaker", "audio_route.speaker", "Speaker", false},
    {"bluetooth", "audio_route.bluetooth", "Bluetooth headset first", false},
    {"earpiece", "audio_route.earpiece", "Earpiece", false},
}};

constexpr std::array<ChoiceEntry, 2> kMobileShareQualityChoices{{
    {"1080p", "share.quality.smooth", "Smooth (1080p 30fps)", false},
    {"1440p", "share.quality.clarity", "Clarity HD (1440p 20fps)", false},
}};

constexpr std::array<ChoiceEntry, 6> kHarmonyCodecChoices{{
    {"auto", "harmony.codec.auto", "Auto", false},
    {"h264", "H.264 (AVC)", "H.264 (AVC)", true},
    {"h265", "H.265 (HEVC)", "H.265 (HEVC)", true},
    {"vp8", "VP8", "VP8", true},
    {"vp9", "VP9", "VP9", true},
    {"av1", "AV1", "AV1", true},
}};

constexpr std::array<ChoiceEntry, 3> kHarmonyEncoderModeChoices{{
    {"auto", "harmony.encoder.auto", "Auto", false},
    {"software", "harmony.encoder.software", "Software", false},
    {"ohos_avcodec", "harmony.encoder.ohos_avcodec", "Hardware (ohos_avcodec)", false},
}};

constexpr std::array<ChoiceEntry, 7> kHarmonyAudioRouteChoices{{
    {"system", "audio_route.system", "Follow System", false},
    {"speaker", "audio_route.speaker", "Speaker", false},
    {"earpiece", "audio_route.earpiece", "Earpiece", false},
    {"bluetooth", "audio_route.bluetooth", "Bluetooth", false},
    {"wired_headset", "audio_route.wired", "Wired Headset", false},
    {"nearlink", "audio_route.nearlink", "NearLink", false},
    {"usb_audio", "audio_route.usb", "USB Audio", false},
}};

constexpr std::array<ChoiceEntry, 3> kHarmonyLanguageChoices{{
    {"system", "Follow System", "Follow System", false},
    {"zh_CN", "Simplified Chinese", "Simplified Chinese", false},
    {"en_US", "English", "English", false},
}};

std::string Trim(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

class LabelResolver {
public:
    explicit LabelResolver(std::string_view labels_json) {
        if (labels_json.empty()) {
            return;
        }
        Json parsed = Json::parse(labels_json.begin(), labels_json.end(), nullptr, false);
        if (parsed.is_object()) {
            labels_ = std::move(parsed);
        }
    }

    std::string tr(std::string_view key, std::string_view fallback) const {
        if (labels_.is_object() && !key.empty()) {
            auto it = labels_.find(std::string(key));
            if (it != labels_.end() && it->is_string()) {
                std::string val = Trim(it->get_ref<const std::string&>());
                if (!val.empty()) {
                    return val;
                }
            }
        }
        return std::string(fallback);
    }

    std::string tr(std::string_view key_and_fallback) const {
        return tr(key_and_fallback, key_and_fallback);
    }

    std::string entryLabel(const ChoiceEntry& entry) const {
        if (entry.fixed_literal) {
            return std::string(entry.default_label);
        }
        return tr(entry.label_key, entry.default_label);
    }

    template <std::size_t N>
    std::string lookupChoiceLabel(const std::array<ChoiceEntry, N>& entries,
                                  std::string_view raw_param) const {
        const std::string norm = Trim(raw_param);
        for (const auto& entry : entries) {
            if (EqualsIgnoreCase(norm, entry.param_value)) {
                return entryLabel(entry);
            }
        }
        return norm;
    }

    template <std::size_t N>
    Json buildChoiceOptionsArray(const std::array<ChoiceEntry, N>& entries) const {
        Json options = Json::array();
        for (const auto& entry : entries) {
            options.push_back(Json{
                {"label", entryLabel(entry)},
                {"paramValue", entry.param_value},
            });
        }
        return options;
    }

    template <std::size_t N>
    std::string joinChoiceLabels(const std::array<ChoiceEntry, N>& entries) const {
        std::string out;
        for (size_t i = 0; i < N; ++i) {
            if (i > 0) {
                out += " / ";
            }
            out += entryLabel(entries[i]);
        }
        return out;
    }

private:
    Json labels_ = Json::object();
};

std::string JoinWith(std::initializer_list<std::string> items, std::string_view sep) {
    std::string out;
    bool first = true;
    for (const auto& item : items) {
        if (item.empty()) {
            continue;
        }
        if (!first) {
            out += sep;
        }
        out += item;
        first = false;
    }
    return out;
}

std::string MakeUiPath(std::initializer_list<std::string> segments) {
    std::string out;
    bool first = true;
    for (const auto& seg : segments) {
        std::string clean = Trim(seg);
        if (clean.empty()) {
            continue;
        }
        if (!first) {
            out += " > ";
        }
        out += clean;
        first = false;
    }
    return out;
}

std::string Bracketed(std::string_view item) {
    std::string out;
    out.reserve(item.size() + 2);
    out.push_back('[');
    out.append(item);
    out.push_back(']');
    return out;
}

std::string BracketedList(std::initializer_list<std::string> items,
                          std::string_view sep = ", ") {
    std::string out;
    bool first = true;
    for (const auto& item : items) {
        if (!first) {
            out += sep;
        }
        out += Bracketed(item);
        first = false;
    }
    return out;
}

std::string ReplaceAll(std::string text, std::string_view from, std::string_view to) {
    if (from.empty()) {
        return text;
    }
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

Json MakeDetailEntry(std::string_view ui_path,
                     std::string_view current_label,
                     std::string_view param_name,
                     const Json& options = Json()) {
    Json obj = Json::object();
    if (!ui_path.empty()) {
        obj["uiPath"] = ui_path;
    }
    obj["currentLabel"] = current_label;
    obj["paramName"] = param_name;
    if (options.is_array() && !options.empty()) {
        obj["options"] = options;
    }
    return obj;
}

std::string JoinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            out.push_back('\n');
        }
        out += lines[i];
    }
    return out;
}

void AppendSharedBaseRules(std::vector<std::string>& lines,
                           const LabelResolver& L,
                           UiGroundingPlatform platform) {
    lines.push_back(
        "Grounding Rule: When explaining how to perform an operation in Cohavora or reporting current client settings, "
        "ALWAYS quote the exact localized menu paths, tab names, button/control labels, and option names below (or in tool 'uiDetails'). "
        "NEVER invent non-existent or removed menu names (e.g., 'User Center', 'Account / Billing', or removed legacy Contacts controls such as 'Group: All', '+ Group', 'Rename Current Group...', 'Delete Current Group'). "
        "NEVER show raw internal enum IDs (such as 'system', 'obsidian', 'business_light', 'light', 'dark', 'teal', 'zh_CN', 'en_US', 'on_hover', 'local_only', 'local_and_remote', 'nvenc', 'qsv', 'amf', 'vaapi', 'ohos_avcodec') "
        "as user-facing UI option labels unless the user explicitly asks for internal parameter values.");

    if (platform != UiGroundingPlatform::Desktop) {
        lines.push_back(
            "- Shared Copilot Interaction & Security Rules: "
            "Modes: " + BracketedList({L.tr("copilot.mode.agent", "Agent"), L.tr("copilot.mode.ask", "Ask")}, " vs ") +
            " (write tools in Agent mode pause and show an interactive Confirm / Cancel card). "
            "'#' context chips: in-meeting supports #meeting-chat, #transcript, #telemetry, #participants, and #schedule; "
            "pre-meeting lobby ONLY supports #schedule. "
            "'/' slash commands: in-meeting only (/summary, /transcript, /diagnose); always available (/schedule, /prefs, /ask, /agent, /clear). "
            "E2EE meetings block context chips, image attachments, and cloud ASR by default until the user taps " +
            Bracketed(L.tr("copilot.e2ee_authorize", "Authorize Context")) + " (tap " +
            Bracketed(L.tr("copilot.e2ee_revoke", "Revoke Authorization")) + " to revoke). "
            "Supports image attachments and voice dictation (" +
            Bracketed(L.tr("copilot.voice_input", "Voice Input")) + ").");
    }

    lines.push_back(
        "- Shared Contacts & Organization Semantics: "
        "Every new contact requires sending a request; only recipient acceptance creates contacts on both sides. "
        "Organization Tree starts collapsed; expanding reveals next-level departments and permitted inline members. "
        "Under own-department visibility ('own_dept'), ancestor departments appear as navigation nodes with restricted member lists. "
        "Employee No. (auto-assigned on joining an organization, immutable) and Job Title (editable only by the organization founder in the Web Org Admin Console) cannot be edited via user profile tools.");

    lines.push_back(
        "  * Web Org Admin Console (founder controls, aligned with Web Admin): top bar [Settings] opens [Organization settings] with "
        "[Default member visibility], [Show employee numbers, departments, and job titles across departments], and client org tree counts ([Direct child count] / [Total member count]). "
        "Click [Confirm changes] to stage changes, then [Apply and notify clients] to review and [Apply and send update] to save and push live. "
        "The Web console department tree also starts collapsed; filtering reveals matching branches.");
}

std::string BuildDesktopGuide(const LabelResolver& L, bool show_console_button) {
    const std::string kSettings = L.tr("Settings");
    const std::string kGeneral = L.tr("General");
    const std::string kVideo = L.tr("Video");
    const std::string kAudio = L.tr("Audio");
    const std::string kSecurity = L.tr("Security");
    const std::string kCopilot = L.tr("Copilot");
    const std::string kAbout = L.tr("About");

    std::vector<std::string> lines;
    lines.push_back("[Client UI Navigation & Operations Guide]");
    AppendSharedBaseRules(lines, L, UiGroundingPlatform::Desktop);

    const std::string account_menu_items = BracketedList({
        L.tr("Personal Profile..."),
        L.tr("Switch Account / Sign In"),
        L.tr("Sign Out"),
    });
    const std::string main_nav_tabs = BracketedList({
        L.tr("Meetings"),
        L.tr("Contacts"),
    }, " / ");
    const std::string secondary_actions = BracketedList({
        L.tr("Schedule Meeting"),
        L.tr("Share Screen"),
        L.tr("All Meetings"),
    }, " / ");

    lines.push_back(
        "- Main Window: Top bar (workspace switcher " + main_nav_tabs + "; " +
        Bracketed(L.tr("AI Copilot")) + ", " + Bracketed(kSettings) + ", " +
        Bracketed(L.tr("Account menu")) + ": " + account_menu_items + "); command bar (" +
        Bracketed(L.tr("Start Instant Meeting")) + " + 9-digit meeting ID input + " +
        Bracketed(L.tr("Join")) + "); secondary row (" + secondary_actions + "; " +
        Bracketed(L.tr("Schedule Meeting")) + " supports " + Bracketed(L.tr("Invitees")) +
        " -> " + Bracketed(L.tr("Select Contacts...")) + ", " +
        Bracketed(L.tr("Enable camera on joining")) + " / " +
        Bracketed(L.tr("Enable microphone on joining")) + ", and per-meeting " +
        Bracketed(L.tr("End-to-end encryption (E2EE) for this meeting")) +
        " toggle editable at creation; default preferences live in " +
        Bracketed(kSettings + " > " + kGeneral + " > " + L.tr("Default Join Preferences")) +
        "; schedule card (" + Bracketed(L.tr("Upcoming Meetings")) + " with " +
        Bracketed(L.tr("Refresh")) + "); bottom " + Bracketed(L.tr("Join Presets")) +
        " strip (Mic / Camera / Encryption quick toggles, " + Bracketed(L.tr("More Settings")) + ").");

    const std::string profile_ro = BracketedList({
        L.tr("Account"),
        L.tr("Employee No."),
        L.tr("Department"),
        L.tr("Job Title"),
    });
    const std::string profile_rw = BracketedList({
        L.tr("Nickname"),
        L.tr("Email"),
        L.tr("Phone"),
        L.tr("Bio"),
    });
    lines.push_back(
        "- " + Bracketed(L.tr("Personal Profile")) + " Dialog (open via " +
        Bracketed(L.tr("Account menu")) + " > " + Bracketed(L.tr("Personal Profile...")) +
        " or " + Bracketed(L.tr("Edit Personal Profile")) + " on self detail card): read-only org/identity fields (" +
        profile_ro + "); editable personal fields (" + profile_rw + " + " +
        Bracketed(L.tr("Save Changes")) + ", editable anytime whether in an organization or not); " +
        Bracketed(L.tr("Account Security")) + " > " + Bracketed(L.tr("Change Login Password")) +
        " card for non-guest password updates; self-only " +
        Bracketed(L.tr("My Employee No. & Organization History (Only Visible to You)")) +
        " list (shows active/historical employee numbers and removal reasons).");

    const std::string contacts_plus_menu = BracketedList({
        L.tr("Add External Contact..."),
        L.tr("New Contact Group..."),
        L.tr("Refresh Contacts"),
    });
    const std::string contacts_seg_tabs = BracketedList({
        L.tr("Contacts"),
        L.tr("Org Tree"),
    }, " / ");
    const std::string contacts_tree_groups =
        Bracketed(L.tr("Starred")) + " -> " + Bracketed(L.tr("My Contacts")) +
        " -> custom groups (right-click: " +
        BracketedList({
            L.tr("Rename Group..."),
            L.tr("Delete Group"),
            L.tr("New Contact Group..."),
        }, " / ") + ") -> " + Bracketed(L.tr("Blocked")) + " (collapsed at bottom)";
    const std::string contact_detail_fields = BracketedList({
        L.tr("Account"),
        L.tr("Employee No."),
        L.tr("Department"),
        L.tr("Job Title"),
        L.tr("Email"),
        L.tr("Phone"),
        L.tr("Bio"),
        L.tr("Remark"),
    });
    const std::string contact_detail_actions = BracketedList({
        L.tr("Voice Call"),
        L.tr("Video Call"),
        L.tr("Schedule Meeting"),
        L.tr("Add Contact"),
        L.tr("Unblock"),
        L.tr("Edit Personal Profile"),
        L.tr("☆ Star"),
        L.tr("Assign to Group"),
        L.tr("Block Contact"),
        L.tr("Unblock Contact"),
        L.tr("Remove from Contacts"),
    });
    lines.push_back(
        "- " + Bracketed(L.tr("Contacts")) + " Workspace: left sidebar has top " +
        Bracketed(L.tr("Search")) + " input + '+' (" + Bracketed(L.tr("More actions")) + ": " +
        contacts_plus_menu + "); standalone " + Bracketed(L.tr("Requests")) +
        " entry row (unread badge; opens right-pane " + Bracketed(L.tr("Add External Contact")) +
        " with " + Bracketed(L.tr("Send Request")) + " and " + Bracketed(L.tr("Contact Requests")) +
        " inbox: " + BracketedList({L.tr("Accept"), L.tr("Decline")}, " / ") +
        "); segmented 2-tab pill " + contacts_seg_tabs +
        " (auto-hidden when user has no organization or during search): " +
        Bracketed(L.tr("Contacts")) + " unified collapsible tree with online/total counters (" +
        contacts_tree_groups + "); " + Bracketed(L.tr("Org Tree")) +
        " initially shows collapsed top-level nodes (expanding reveals next level and inline members with " +
        Bracketed(L.tr("Lead")) + " badge; own-dept ancestors may show " +
        Bracketed(L.tr("Own dept only")) +
        "; branch counters show direct child-node count by default or distinct permitted members when configured; "
        "exact account in " + Bracketed(L.tr("Search")) +
        " finds users across departments); right contact detail card (fields: " +
        contact_detail_fields + "; actions: " + contact_detail_actions + "; self card hides " +
        Bracketed(L.tr("Remark")) + " and shows " + Bracketed(L.tr("Edit Personal Profile")) +
        " + self-only " +
        Bracketed(L.tr("My Employee No. & Organization History (Only Visible to You)")) + ").");

    lines.push_back(
        "- " + Bracketed(L.tr("Join Meeting")) + " Dialog: " +
        L.tr("Meeting ID") + " / " + L.tr("Display Name") + ", " +
        BracketedList({
            L.tr("Enable microphone on joining"),
            L.tr("Enable camera on joining"),
        }, " / ") + ", expandable " +
        Bracketed(L.tr("Encryption / Security Settings")) + " & " +
        Bracketed(L.tr("Advanced LiveKit Connection")) + ".");

    const std::string copilot_header_menu = BracketedList({
        L.tr("Model Name"),
        L.tr("Reasoning Effort"),
        L.tr("Refresh Available Models"),
        L.tr("Configure Endpoint & API Key..."),
    });
    const std::string copilot_more_menu = BracketedList({
        L.tr("New Chat"),
        L.tr("Clear Conversation"),
        L.tr("Export Conversation (.md)"),
        L.tr("Copilot Settings..."),
    });
    const std::string copilot_history_actions = BracketedList({
        L.tr("+ New Chat"),
        L.tr("Rename..."),
        L.tr("Delete"),
        L.tr("Export .md"),
    });
    lines.push_back(
        "- " + Bracketed(L.tr("AI Copilot")) + " Drawer: header quick actions (" +
        BracketedList({
            L.tr("New chat"),
            L.tr("Open Copilot settings"),
        }) + ", " + Bracketed(L.tr("Expand panel width")) + "/" +
        Bracketed(L.tr("Restore default panel width")) + ", more menu: " + copilot_more_menu +
        "); " + Bracketed(L.tr("Conversation History")) + " view (" + copilot_history_actions +
        "); model menu (" + copilot_header_menu +
        "); composer ('+' context chips #meeting-chat/#transcript/#telemetry/#participants/#schedule & " +
        Bracketed(L.tr("Attach image...")) + ", '/' slash commands, " +
        Bracketed(L.tr("Dictation")) + " voice input card); footer mode/permission menu (" +
        Bracketed(L.tr("Interactive (Agent tools)")) + " vs " +
        Bracketed(L.tr("Ask (Read-only Q&A)")) + "; " +
        BracketedList({
            L.tr("Manual permissions (confirm actions)"),
            L.tr("Confirm all tools (strict)"),
        }) + ").");

    const std::string settings_tabs = JoinWith({kGeneral, kVideo, kAudio, kSecurity, kCopilot, kAbout}, " | ");
    lines.push_back(
        "- " + Bracketed(kSettings) + " Navigation Tabs (exact 6 pages, with " +
        Bracketed(L.tr("Search settings...")) + " search bar; groups " +
        Bracketed(L.tr("Preferences")) + ": " + kGeneral + "/" + kVideo + "/" + kAudio + "; " +
        Bracketed(L.tr("Advanced & Integrations")) + ": " + kSecurity + "/" + kCopilot + "/" +
        kAbout + "): " + settings_tabs);

    const std::string join_default_checks = BracketedList({
        L.tr("Enable camera on joining"),
        L.tr("Enable microphone on joining"),
        L.tr("Use computer audio when joining"),
    });
    const std::string display_window_checks = BracketedList({
        L.tr("Show the active speaker"),
        L.tr("Stay in the meeting when the screen is locked"),
        L.tr("Quit when the main window is closed"),
    });
    const std::string share_display_checks = BracketedList({
        L.tr("Hide floating toolbars and panels from shared view"),
        L.tr("Show colored border around shared screen or window"),
        L.tr("Auto-collapse floating toolbar when idle"),
        L.tr("Show floating video window while main window is minimized"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kGeneral) + ": " +
        Bracketed(L.tr("Appearance & Language")) + " (" + Bracketed(L.tr("Theme")) + ": " +
        L.joinChoiceLabels(kDesktopThemeChoices) + "; " + Bracketed(L.tr("Language")) + ": " +
        L.joinChoiceLabels(kDesktopLanguageChoices) + "); " +
        Bracketed(L.tr("Default Join Preferences")) + " (" + join_default_checks + "); " +
        Bracketed(L.tr("Meeting Display & Window")) + " (" +
        Bracketed(L.tr("Participant names in meetings")) + ": " +
        L.joinChoiceLabels(kNameDisplayChoices) + "; " + display_window_checks + "); " +
        Bracketed(L.tr("Screen Sharing Display")) + " (" +
        Bracketed(L.tr("Display Mode")) + ": " +
        L.joinChoiceLabels(kScreenSharePresentationModeChoices) + "; " +
        Bracketed(L.tr("Floating Video View")) + ": " +
        L.joinChoiceLabels(kScreenShareFloatingVideoModeChoices) + "; " +
        share_display_checks + ").");

    const std::string codec_choices = L.joinChoiceLabels(kDesktopVideoCodecChoices);
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kVideo) + ": " +
        Bracketed(L.tr("Camera & Preview")) + " (" + Bracketed(L.tr("Camera")) +
        " device selector, " + Bracketed(L.tr("Enable camera on joining")) + ", " +
        Bracketed(L.tr("HD Camera Quality")) + " + resolution); " +
        Bracketed(L.tr("Publishing codec")) + " -> " +
        Bracketed(L.tr("Video encoder")) + " (" + L.joinChoiceLabels(kDesktopVideoEncoderChoices) + "), " +
        Bracketed(L.tr("Camera codec")) + " (" + codec_choices + "), " +
        Bracketed(L.tr("Screen share codec")) + " (" + codec_choices + "), " +
        Bracketed(L.tr("Screen share resolution")) + " (" +
        L.joinChoiceLabels(kDesktopScreenShareResChoices) + "), " +
        Bracketed(L.tr("Screen share frame rate")) + " (15/20/30 FPS); " +
        Bracketed(L.tr("Receive quality & Mirror")) + " -> " +
        Bracketed(L.tr("Simulcast resolution matching")) + " (" +
        L.joinChoiceLabels(kReceiveMatchChoices) + "), " +
        Bracketed(L.tr("Mirror Video")) + " (" +
        L.tr("Mirror only my preview") + " / " + L.tr("Mirror for all participants") + ").");

    const std::string audio_enhancements = BracketedList({
        L.tr("Echo cancellation (AEC)"),
        L.tr("Noise suppression (ANS)"),
        L.tr("Automatic gain control (AGC)"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kAudio) + ": " +
        Bracketed(L.tr("Input & Output Devices")) + " (" +
        Bracketed(L.tr("Speaker")) + " + " + Bracketed(L.tr("Test Speaker")) + ", " +
        Bracketed(L.tr("Microphone")) + " + " + Bracketed(L.tr("Test Microphone")) + "); " +
        Bracketed(L.tr("Audio Behavior")) + " (" +
        BracketedList({
            L.tr("Enable microphone on joining"),
            L.tr("Use computer audio when joining"),
            L.tr("Hold Space to temporarily unmute"),
        }) + "); " + Bracketed(L.tr("Noise Reduction and Audio Enhancement")) +
        " (" + audio_enhancements + ").");

    const std::string e2ee_checks = BracketedList({
        L.tr("Encrypt quick meetings"),
        L.tr("Encrypt screen sharing"),
        L.tr("Encrypt meetings joined from meeting details"),
        L.tr("Encrypt all meetings"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kSecurity) + ": " +
        Bracketed(L.tr("End-to-end encryption (E2EE)")) + " (" + e2ee_checks + "); " +
        Bracketed(L.tr("Encryption key")) + " (session memory only; " +
        BracketedList({L.tr("Save key"), L.tr("Clear key")}) +
        "; E2EE supports VP8 / H.264); " + Bracketed(L.tr("Account Security")) +
        " -> " + Bracketed(L.tr("Change Login Password")) +
        " card (verify current password and set new login password for non-guest accounts).");

    const std::string copilot_conn = BracketedList({
        L.tr("Active Profile"),
        L.tr("Display Name"),
        L.tr("Protocol Dialect"),
        L.tr("Base URL / Endpoint"),
        L.tr("API Key / Bearer Token"),
        L.tr("Save Key"),
        L.tr("Clear Key"),
        L.tr("Test Connection"),
        L.tr("Persist encrypted API key on this device (DPAPI / Keyring)"),
    });
    const std::string copilot_model = BracketedList({
        L.tr("Model Name"),
        L.tr("Refresh Models"),
        L.tr("Reasoning Effort"),
        L.tr("Save Copilot chat history locally per account"),
        L.tr("Clear Saved History"),
    });
    const std::string copilot_prompt = BracketedList({
        L.tr("System Prompt"),
        L.tr("Max Context Messages"),
        L.tr("Temperature"),
        L.tr("Connect Timeout"),
        L.tr("Idle Timeout"),
    });
    const std::string copilot_stt = BracketedList({
        L.tr("Speech Endpoint URL (HTTP / WSS)"),
        L.tr("Speech API Key"),
        L.tr("Save Key"),
        L.tr("Clear Key"),
        L.tr("Test Connection"),
        L.tr("Recognition Protocol"),
        L.tr("Speech Model"),
        L.tr("Language"),
        L.tr("Auto-Send Pause"),
        L.tr("VAD Threshold"),
        L.tr("VAD Silence Split"),
    });
    const std::string copilot_trans = BracketedList({
        L.tr("Target Language"),
        L.tr("Translation Profile"),
        L.tr("Translation Model Override"),
        L.tr("Translation Prompt"),
        L.tr("Max Concurrent Streaming Connections"),
        L.tr("Idle Stream Release"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kCopilot) + ": " +
        Bracketed(L.tr("Connection Profile")) + " (" + copilot_conn + "); " +
        Bracketed(L.tr("Model & Reasoning")) + " (" + copilot_model + "); " +
        Bracketed(L.tr("Prompt & Runtime Options")) + " (" + copilot_prompt + "); " +
        Bracketed(L.tr("Speech Recognition & Dictation (ASR / STT)")) + " (" + copilot_stt + "); " +
        Bracketed(L.tr("Live Translation & Room Agent")) + " (" + copilot_trans + ").");

    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kAbout) + ": version info, " +
        BracketedList({L.tr("Check for Updates"), L.tr("Diagnostic Logs...")}) + ".");

    lines.push_back("- In-Meeting Operations:");
    const std::string speaker_layouts = JoinWith({
        L.tr("room:Right member list", "Right member list"),
        L.tr("room:Top member list", "Top member list"),
        L.tr("room:Upper L", "Upper L"),
        L.tr("room:Lower L", "Lower L"),
        L.tr("room:Floating list", "Floating list") + " (" + L.tr("room:Open in separate window", "Open in separate window") + ")",
    }, " / ");
    const std::string per_screen = ReplaceAll(L.tr("room:%1 per screen", "%1 per screen"), "%1", "9/25/49");
    std::string top_bar_extra;
    if (show_console_button) {
        top_bar_extra = "; " + Bracketed(L.tr("Console")) + " / " + Bracketed(L.tr("Simulate")) +
            " (" + Bracketed(L.tr("Simulate Scenario")) + ") chips";
    }
    lines.push_back(
        "  * Top Bar: " + Bracketed(L.tr("Meetings")) + " + duration timer; network signal icon (" +
        Bracketed(L.tr("Meeting telemetry")) + " with " + Bracketed(L.tr("Reports")) +
        "); Meeting ID badge (click to copy); active speaker pill; " +
        Bracketed(L.tr("room:Layout", "Layout")) + " popup (" +
        BracketedList({L.tr("room:Gallery", "Gallery"), per_screen}) + ", " +
        Bracketed(L.tr("room:Speaker layouts", "Speaker layouts")) + ": " + speaker_layouts + ", " +
        Bracketed(L.tr("room:Show only speaking people in the member list", "Show only speaking people in the member list")) +
        ")" + top_bar_extra + ".");

    const std::string media_toggles =
        Bracketed(L.tr("Mute")) + "/" + Bracketed(L.tr("Unmute")) + ", " +
        Bracketed(L.tr("Speaker")) + "/" + Bracketed(L.tr("Enable Speaker")) + ", " +
        Bracketed(L.tr("Start Video")) + "/" + Bracketed(L.tr("Stop Video"));
    const std::string share_controls =
        Bracketed(L.tr("Share Screen")) + "/" + Bracketed(L.tr("Stop Sharing")) + " (" +
        L.tr("Select a Source to Share") + ": " +
        Bracketed(L.tr("Screen")) + "/" + Bracketed(L.tr("Window")) + ", " +
        Bracketed(L.tr("Screen share resolution")) + ", " +
        Bracketed(L.tr("Screen share frame rate")) + "; active share banner: " +
        BracketedList({L.tr("Share quality"), L.tr("Annotate"), L.tr("Shared audio")}) + ")";
    const std::string more_items = BracketedList({
        L.tr("Raise Hand") + "/" + L.tr("Lower Hand"),
        L.tr("Keypad (DTMF)..."),
        L.tr("Local Recording"),
        L.tr("Diagnostic Logs..."),
    });
    std::string more_extra = show_console_button ? (", " + Bracketed(L.tr("Simulate Scenario"))) : std::string();
    lines.push_back(
        "  * Bottom Toolbar: " + media_toggles +
        " (click icon to toggle; dropdown arrow or right-click to pick device; hold Space to temporarily unmute); " +
        share_controls + "; " + Bracketed(L.tr("Invite")) + " (" +
        Bracketed(L.tr("Copy Meeting ID Invitation")) + " / " + Bracketed(L.tr("Invite Contacts...")) +
        "); " + Bracketed(L.tr("More")) + " (" + more_items + more_extra + "); " +
        Bracketed(L.tr("Participants")) + "; " + Bracketed(L.tr("Chat")) +
        " (text/image/file); " + Bracketed(L.tr("Whiteboard")) + "; " +
        Bracketed(kCopilot) + "; " + Bracketed(L.tr("End Meeting")) + " (host: " +
        Bracketed(L.tr("Leave Only")) + " / " + Bracketed(L.tr("End for Everyone")) +
        "; participant: " + Bracketed(L.tr("Leave Meeting")) + ").");

    const std::string host_actions = BracketedList({
        L.tr("Mute Participant"),
        L.tr("Request Unmute"),
        L.tr("Turn Off Participant Video"),
        L.tr("Request Camera On"),
        L.tr("Lower Hand"),
        L.tr("Transfer Host"),
        L.tr("Remove from Meeting"),
    });
    lines.push_back(
        "  * " + Bracketed(L.tr("Participants")) + " Sidebar & Moderation: search bar; self '...' (" +
        Bracketed(L.tr("Mute Myself")) + "/" + Bracketed(L.tr("Enable Microphone")) + ", " +
        Bracketed(L.tr("Turn Off Camera")) + "/" + Bracketed(L.tr("Turn On Camera")) + ", " +
        Bracketed(L.tr("Raise Hand")) + "/" + Bracketed(L.tr("Lower Hand")) + "); host buttons (" +
        BracketedList({L.tr("Mute All"), L.tr("Unmute"), L.tr("Lower All Hands")}) +
        ") & participant '...' (" + host_actions + ").");

    const std::string wb_tools = BracketedList({
        L.tr("wb:Pen", "Pen"),
        L.tr("wb:Highlighter", "Highlighter"),
        L.tr("wb:Line", "Line"),
        L.tr("wb:Text", "Text"),
        L.tr("wb:Eraser", "Eraser"),
        L.tr("wb:Laser", "Laser"),
        L.tr("wb:Pan", "Pan"),
    });
    const std::string wb_pages = BracketedList({
        L.tr("wb:Add page", "Add page"),
        L.tr("wb:Import image", "Import image"),
        L.tr("wb:Fit page", "Fit page"),
        L.tr("wb:Export PNG", "Export PNG"),
        L.tr("wb:Clear page", "Clear page"),
        L.tr("wb:Lock board", "Lock board"),
        L.tr("wb:Participants can draw", "Participants can draw"),
    });
    lines.push_back(
        "  * " + Bracketed(L.tr("Whiteboard")) + " Panel: " +
        BracketedList({
            L.tr("wb:Local whiteboard", "Local whiteboard"),
            L.tr("wb:Collaborative whiteboard", "Collaborative whiteboard"),
        }, " / ") + "; tools (" + wb_tools + "); pages & host controls (" + wb_pages + ").");

    const std::string tile_items =
        Bracketed(L.tr("tile:Lock this view", "Lock this view")) + "/" +
        Bracketed(L.tr("tile:Unlock this view", "Unlock this view")) + ", " +
        Bracketed(L.tr("tile:Stop receiving all other video", "Stop receiving all other video")) + "/" +
        Bracketed(L.tr("tile:Resume receiving other video", "Resume receiving other video")) + ", " +
        Bracketed(L.tr("tile:Open in separate window", "Open in separate window")) + ", " +
        Bracketed(L.tr("tile:Remote control", "Remote control")) + "/" +
        Bracketed(L.tr("tile:End remote control", "End remote control"));
    lines.push_back(
        "  * Video Stage & Screen View: tile menu " + Bracketed(L.tr("tile:For my layout", "For my layout")) +
        " (" + tile_items + "); multi-page " + Bracketed(L.tr("room:Video pages", "Video pages")) +
        " (" + BracketedList({
            L.tr("room:Previous video page", "Previous video page"),
            L.tr("room:Next video page", "Next video page"),
            L.tr("room:Jump to page", "Jump to page"),
        }) + ").");

    return JoinLines(lines);
}

std::string BuildAndroidGuide(const LabelResolver& L) {
    const std::string tab_meetings = L.tr("nav.meetings", "Meetings");
    const std::string tab_contacts = L.tr("nav.contacts", "Contacts");
    const std::string tab_in_meeting = L.tr("nav.in_meeting", "In Meeting");
    const std::string tab_settings = L.tr("nav.settings", "Settings");

    std::vector<std::string> lines;
    lines.push_back("[Mobile UI Navigation Guide]");
    AppendSharedBaseRules(lines, L, UiGroundingPlatform::Android);

    lines.push_back(
        "- Android Navigation Shell: Bottom glass bar (or left rail on >=600dp screens) has tabs " +
        BracketedList({tab_meetings, tab_contacts, tab_in_meeting, tab_settings}, " / ") +
        " (" + Bracketed(tab_in_meeting) + " appears dynamically only while an active meeting is joined).");

    lines.push_back(
        "- " + Bracketed(tab_meetings) + " Lobby Screen: Top bar (avatar -> " +
        Bracketed(L.tr("home.edit_profile", "Edit profile")) + ", user ID pill tap-to-copy, " +
        Bracketed(L.tr("home.ai_assistant", "AI Assistant")) + ", " +
        Bracketed(L.tr("home.refresh_schedule", "Refresh schedule")) + "); multi-device banner (" +
        Bracketed(L.tr("home.signed_in_devices", "Signed-in Devices")) + "); primary cards (" +
        Bracketed(L.tr("home.quick_meeting", "Quick Meeting")) + ", " +
        Bracketed(L.tr("home.join_meeting", "Join Meeting")) +
        " with Meeting ID, optional passcode, mic/camera/E2EE toggles); quick action pills (" +
        BracketedList({
            L.tr("home.schedule", "Schedule"),
            L.tr("home.wireless_share", "Wireless Share"),
        }) + "); " + Bracketed(L.tr("home.lobby_assistant", "Lobby AI Assistant")) +
        " sheet card; " + Bracketed(L.tr("home.today_upcoming", "Today & Upcoming")) +
        " schedule list (" + Bracketed(L.tr("home.new_schedule", "+ New")) + ", " +
        BracketedList({
            L.tr("home.join_now", "Join Now"),
            L.tr("home.enter", "Enter"),
            L.tr("home.rejoin", "Rejoin"),
        }, " / ") + ", detail sheet with " +
        BracketedList({
            L.tr("home.copy_invite", "Copy Invite"),
            L.tr("home.edit", "Edit"),
            L.tr("home.cancel_meeting", "Cancel Meeting"),
        }) + "). Note: Account password and biometric quick sign-in live under " +
        Bracketed(tab_settings + " > " + L.tr("settings.sharing_security", "Sharing & Security") +
                  " > " + L.tr("settings.security_e2ee", "Security & E2EE")) + ", not on the lobby screen.");

    lines.push_back(
        "- " + Bracketed(tab_contacts) + " Workspace: Top bar (" +
        BracketedList({
            L.tr("contacts.manage_groups", "Manage Groups"),
            L.tr("contacts.refresh", "Refresh"),
            L.tr("contacts.requests", "Contact requests"),
        }) + "); " + Bracketed(L.tr("contacts.search", "Search contacts or directory")) +
        " (local filter + remote " + Bracketed(L.tr("contacts.directory_matches", "Directory Matches")) +
        "); collapsible " + Bracketed(L.tr("contacts.new_requests", "New Contact Requests")) +
        " (" + Bracketed(L.tr("contacts.accept", "Accept")) + " / " +
        Bracketed(L.tr("contacts.decline", "Decline")) + "); horizontal starred strip; 2 segmented tabs " +
        BracketedList({
            L.tr("contacts.tab_groups", "Groups"),
            L.tr("contacts.tab_org", "Organization"),
        }, " / ") + " (note: there is NO 'Personal Contacts' tab and NO block-contact button in Android UI); detail sheet (" +
        BracketedList({
            L.tr("contacts.voice_call", "Voice Call"),
            L.tr("contacts.video_call", "Video Call"),
            L.tr("contacts.edit_alias_groups", "Edit Alias & Groups"),
            L.tr("contacts.add_contact", "Add Contact"),
            L.tr("contacts.favorite", "Favorite"),
            L.tr("contacts.remove_contact", "Remove Contact"),
        }) + ").");

    lines.push_back(
        "- " + Bracketed(tab_settings) + " Hierarchy (search bar + profile card + 3 groups / 5 pages): "
        "1) " + Bracketed(L.tr("settings.group.meeting_prefs", "Meeting Preferences")) + " > " +
        Bracketed(L.tr("settings.general_appearance", "General & Appearance")) + " (" +
        Bracketed(L.tr("settings.theme", "Appearance Theme (Instant Switch)")) + ": " +
        L.joinChoiceLabels(kMobileThemeChoices) + "; " +
        Bracketed(L.tr("settings.language", "Language")) + ": " +
        L.joinChoiceLabels(kHarmonyLanguageChoices) + "; " +
        BracketedList({
            L.tr("settings.mic_on_join", "Turn on microphone when joining"),
            L.tr("settings.cam_on_join", "Turn on camera when joining"),
            L.tr("settings.show_network_hud", "Show live network status in meetings"),
            L.tr("settings.keep_screen_on", "Keep screen on during meeting"),
        }) + "); "
        "2) " + Bracketed(L.tr("settings.audio_video", "Audio & Video")) + ": sub-tab " +
        Bracketed(L.tr("settings.av.audio", "Audio & Devices")) + " (" +
        Bracketed(L.tr("settings.audio_route", "Default audio route")) + ": " +
        L.joinChoiceLabels(kAndroidAudioRouteChoices) + ", mic/speaker self-check, " +
        Bracketed(L.tr("settings.ai_denoise", "AI Audio Denoise & 3A Coordination")) +
        ") | sub-tab " + Bracketed(L.tr("settings.av.video", "Video & Encoding")) + " (" +
        Bracketed(L.tr("settings.cam_preview", "Camera2 local preview check")) + ", " +
        Bracketed(L.tr("settings.preview_cam", "Preview camera")) + ", " +
        Bracketed(L.tr("settings.mirror_preview", "Mirror local preview")) + ", " +
        Bracketed(L.tr("settings.cam_resolution", "Camera resolution for the next meeting")) +
        " 360p/540p/720p/1080p, " +
        Bracketed(L.tr("settings.hw_encoder", "Hardware encoder preference")) + ": " +
        L.joinChoiceLabels(kAndroidCodecChoices) + ", .chvpack plugins); "
        "3) " + Bracketed(L.tr("settings.sharing_security", "Sharing & Security")) + ": sub-tab " +
        Bracketed(L.tr("settings.share_tab", "Screen Sharing")) + " (" +
        BracketedList({
            L.tr("settings.share_privacy_shield", "Screen share privacy shield"),
            L.tr("settings.share_audio", "Share device audio by default"),
            L.tr("settings.share_call_prot", "System call protection during share"),
            L.tr("settings.share_dnd", "System Do Not Disturb during share"),
            L.tr("settings.share_floating", "Cross-app floating control bar"),
            L.tr("settings.share_prompt", "Show protection prompt before sharing"),
        }) + ") | sub-tab " + Bracketed(L.tr("settings.security_e2ee", "Security & E2EE")) + " (" +
        BracketedList({
            L.tr("settings.e2ee_default", "Enable meeting E2EE by default"),
            L.tr("settings.e2ee_key", "Meeting shared key (printable ASCII)"),
            L.tr("settings.biometric", "Fingerprint / Face Quick Sign-In"),
            L.tr("settings.change_password", "Change Login Password"),
        }) + "); "
        "4) " + Bracketed(L.tr("settings.group.ai_collab", "AI & Collaboration")) + " > " +
        Bracketed(L.tr("settings.ai_assistant", "AI Assistant")) + ": sub-tabs " +
        BracketedList({
            L.tr("settings.ai.config", "Models & Chat"),
            L.tr("settings.ai.speech", "Speech & Dictation (ASR)"),
            L.tr("settings.ai.copilot", "Live Translation & Agent"),
        }) + " (note: Copilot action & directory permissions live in " +
        Bracketed(L.tr("settings.ai.config", "Models & Chat") + " > " +
                  L.tr("settings.ai.permissions", "Assistant Permissions & Context Boundaries")) +
        ", NOT inside the Copilot chat panel); "
        "5) " + Bracketed(L.tr("settings.group.system", "System & Support")) + " > " +
        Bracketed(L.tr("settings.about_diag", "Diagnostics & About")) + ": " +
        BracketedList({
            L.tr("settings.about.update", "Version & Updates"),
            L.tr("settings.about.diag", "Kernel & Diagnostics"),
        }) + ".");

    lines.push_back(
        "- " + Bracketed(tab_in_meeting) + " Stage & Controls: "
        "Top bar (E2EE shield, meeting title tap-to-copy ID, raised hands badge, QoS pill -> " +
        Bracketed(L.tr("meeting.qos_sheet", "Live QoS · A/V Diagnostics")) + ", share/recording pills, " +
        BracketedList({
            L.tr("meeting.pip", "Picture-in-Picture"),
            L.tr("meeting.switch_cam", "Switch camera"),
            L.tr("meeting.switch_layout", "Switch layout"),
            L.tr("meeting.leave", "Leave"),
        }) + "); "
        "Bottom toolbar has EXACTLY 6 primary buttons: " +
        BracketedList({
            L.tr("meeting.mic", "Mic On") + "/" + L.tr("meeting.muted", "Muted"),
            L.tr("meeting.speaker_btn", "Speaker") + "/" + L.tr("meeting.audio_off", "Audio Off"),
            L.tr("meeting.video", "Video On") + "/" + L.tr("meeting.video_off", "Video Off"),
            L.tr("meeting.share", "Share") + "/" + L.tr("meeting.stop_share", "Stop Share"),
            L.tr("meeting.chat", "Chat"),
            L.tr("meeting.more", "More"),
        }) + " (note: the bottom " + Bracketed(L.tr("meeting.speaker_btn", "Speaker")) +
        " button ONLY toggles speaker mute, while Audio Route selection, Whiteboard, and AI Copilot are ALL inside " +
        Bracketed(L.tr("meeting.more", "More")) + " -> " +
        Bracketed(L.tr("meeting.more_sheet", "More Meeting Actions")) + "); "
        "Inside " + Bracketed(L.tr("meeting.more_sheet", "More Meeting Actions")) + ": " +
        BracketedList({
            L.tr("meeting.raise_hand", "Raise Hand"),
            L.tr("meeting.captions", "Show Captions"),
            L.tr("meeting.participants", "Participants"),
            L.tr("meeting.invite_contacts", "Invite contacts"),
            L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes"),
            L.tr("meeting.whiteboard", "Whiteboard"),
            L.tr("meeting.local_record", "Local Record"),
            L.tr("meeting.audio_route_tile", "Audio: ..."),
            L.tr("meeting.av_stats", "A/V Stats"),
            L.tr("meeting.share_shield", "Share Shield"),
            L.tr("meeting.voice_mode", "Voice Mode"),
            L.tr("meeting.pip_tile", "PiP"),
            L.tr("meeting.dtmf", "Keypad (DTMF)"),
            L.tr("meeting.reenter_key", "Re-enter Key"),
            L.tr("meeting.danmaku", "Show Danmaku"),
            L.tr("meeting.polls", "Polls"),
            L.tr("meeting.effects", "Effects & Plugins"),
            L.tr("meeting.settings", "Settings"),
        }) + "; stage corner buttons during share/landscape (" +
        BracketedList({
            L.tr("meeting.remote_control", "Request remote control"),
            L.tr("meeting.annotate_shared", "Annotate on shared screen"),
            L.tr("meeting.landscape", "Switch to landscape"),
        }) + ").");

    lines.push_back(
        "- Copilot Presentation (Android): Opens as a bottom ModalBottomSheet via lobby " +
        Bracketed(L.tr("home.lobby_assistant", "Lobby AI Assistant")) + " or in-meeting " +
        Bracketed(L.tr("meeting.more", "More")) + " -> " +
        Bracketed(L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes")) + " -> " +
        Bracketed(L.tr("copilot.tab_copilot", "AI Copilot")) + " tab (beside " +
        Bracketed(L.tr("copilot.tab_minutes", "Minutes & Captions")) + ").");

    return JoinLines(lines);
}

std::string BuildHarmonyGuide(const LabelResolver& L) {
    const std::string tab_home = L.tr("nav.home", "Home");
    const std::string tab_contacts = L.tr("nav.contacts", "Contacts");
    const std::string tab_meeting = L.tr("nav.meeting", "Meeting");
    const std::string tab_settings = L.tr("nav.settings", "Settings");

    std::vector<std::string> lines;
    lines.push_back("[Mobile UI Navigation Guide]");
    AppendSharedBaseRules(lines, L, UiGroundingPlatform::HarmonyOS);

    lines.push_back(
        "- HarmonyOS Navigation Shell: Bottom glass bar (or left rail on >=600vp screens) has tabs " +
        BracketedList({tab_home, tab_contacts, tab_meeting, tab_settings}, " / ") +
        " (" + Bracketed(tab_meeting) + " appears dynamically only while in an active meeting and renders full-screen).");

    lines.push_back(
        "- " + Bracketed(tab_home) + " Screen: Top bar (avatar -> " +
        Bracketed(L.tr("home.edit_profile", "Edit Profile")) + ", ID pill tap-to-copy, " +
        Bracketed(L.tr("home.ai_copilot", "AI Copilot")) + ", " +
        Bracketed(L.tr("home.refresh", "Refresh")) + "); multi-device banner (" +
        Bracketed(L.tr("home.signed_in_devices", "Signed-in Devices")) + "); Hero card (" +
        Bracketed(L.tr("home.quick_meeting", "Quick Meeting")) + ", " +
        Bracketed(L.tr("home.join_meeting", "Join Meeting")) + "); quick action pills (" +
        BracketedList({
            L.tr("home.schedule", "Schedule"),
            L.tr("home.wireless_share", "Wireless Share"),
            L.tr("home.ai_minutes", "AI Minutes"),
        }) + "); " + Bracketed(L.tr("home.lobby_copilot", "Lobby AI Copilot")) +
        " card; " + Bracketed(L.tr("home.today_upcoming", "Upcoming Schedule")) +
        " and " + Bracketed(L.tr("home.recent_history", "Recent History & Minutes")) + ".");

    lines.push_back(
        "- " + Bracketed(tab_contacts) + " Workspace: Top bar (" +
        BracketedList({L.tr("contacts.refresh", "Refresh"), L.tr("contacts.add", "+ Add")}) +
        "); " + Bracketed(L.tr("contacts.search", "Search name, account, employee ID, department, or title")) +
        " (local + remote " + Bracketed(L.tr("contacts.directory_results", "Directory Search Results")) +
        "); collapsible " + Bracketed(L.tr("contacts.friend_requests", "Friend Requests")) +
        " (" + Bracketed(L.tr("contacts.accept", "Accept")) + " / " +
        Bracketed(L.tr("contacts.reject", "Reject")) + "); " +
        Bracketed(L.tr("contacts.starred", "Starred Contacts")) + " strip; 2 sub-tabs " +
        BracketedList({
            L.tr("contacts.tab_contacts_groups", "Contacts & Groups"),
            L.tr("contacts.tab_org", "Organization"),
        }, " / ") + " (" + Bracketed(L.tr("contacts.manage_groups", "Manage Groups")) + ", " +
        Bracketed(L.tr("contacts.expand_all", "Expand All")) + "/" +
        Bracketed(L.tr("contacts.collapse_all", "Collapse All")) + ", " +
        Bracketed(L.tr("contacts.load_more", "Load More Members")) +
        "; note: NO block-contact button in HarmonyOS UI); detail sheet (" +
        BracketedList({
            L.tr("contacts.star", "Star"),
            L.tr("contacts.remark", "Remark / Alias"),
            L.tr("contacts.contact_groups", "Contact Groups"),
            L.tr("contacts.audio_call", "Audio Call"),
            L.tr("contacts.video_call", "Video Call"),
            L.tr("contacts.invite_meeting", "Invite to Meeting"),
            L.tr("contacts.remove_contact", "Remove Contact"),
        }) + ").");

    lines.push_back(
        "- " + Bracketed(tab_settings) + " Hierarchy (search bar + quick tags + 7 sub-pages + " +
        Bracketed(L.tr("settings.sign_out", "Sign Out (Clear Encrypted Session)")) + "): "
        "1) " + Bracketed(L.tr("settings.profile_account", "Profile & Account")) + " (" +
        BracketedList({
            L.tr("home.edit_profile", "Edit Profile"),
            L.tr("settings.open_minutes", "Open AI Minutes History"),
            L.tr("settings.change_password", "Account Security / Change Login Password"),
        }) + "); "
        "2) " + Bracketed(L.tr("settings.group.meeting_media", "Meeting & Media")) + " > " +
        Bracketed(L.tr("settings.general_appearance", "General & Appearance")) + " (" +
        Bracketed(L.tr("settings.theme", "Appearance (Live Hot-Swap)")) + ": " +
        L.joinChoiceLabels(kMobileThemeChoices) + "; " +
        Bracketed(L.tr("settings.language", "App Language")) + ": " +
        L.joinChoiceLabels(kHarmonyLanguageChoices) + "; " +
        BracketedList({
            L.tr("settings.mic_on_join", "Microphone On at Join"),
            L.tr("settings.cam_on_join", "Camera On at Join"),
            L.tr("settings.speaker_default", "Speakerphone by Default"),
            L.tr("settings.show_network_hud", "Show Network QoS HUD"),
            L.tr("settings.keep_screen_on", "Keep Screen On in Meeting"),
        }) + "); "
        "3) " + Bracketed(L.tr("settings.audio_video", "Audio & Video")) + ": sub-tab " +
        Bracketed(L.tr("settings.av.video", "Video & Encoder")) + " (" +
        BracketedList({
            L.tr("settings.mirror_cam", "Mirror Local Camera"),
            L.tr("settings.prefer_front_cam", "Prefer Front Camera by Default"),
            L.tr("settings.video_quality", "Video Quality Preset"),
            L.tr("settings.encoder_policy", "Encoder Acceleration Policy"),
        }) + ": " + L.joinChoiceLabels(kHarmonyEncoderModeChoices) + ", " +
        Bracketed(L.tr("settings.video_codec", "Preferred Video Codec")) + ": " +
        L.joinChoiceLabels(kHarmonyCodecChoices) + ", " +
        Bracketed(L.tr("settings.beauty", "Beauty")) + ") | sub-tab " +
        Bracketed(L.tr("settings.av.audio", "Audio & Recorder")) + " (" +
        Bracketed(L.tr("settings.audio_route", "Audio Output Route")) + ": " +
        L.joinChoiceLabels(kHarmonyAudioRouteChoices) + ", mic level/speaker tone/3s loopback test, DSP NS/AGC/AEC, " +
        Bracketed(L.tr("settings.ai_denoise", "AI Audio Denoise & Media Plugins")) + ", " +
        Bracketed(L.tr("settings.wav_recorder", "Local WAV Recorder & Prejoin Check")) + "); "
        "4) " + Bracketed(L.tr("settings.share_privacy", "Share & Privacy")) + " (" +
        BracketedList({
            L.tr("settings.share_audio", "Capture System Audio"),
            L.tr("settings.share_privacy_shield", "Privacy Window Shield"),
            L.tr("settings.share_call_shield", "Incoming Call Shield"),
            L.tr("settings.share_floating", "Floating Control Bar"),
            L.tr("settings.share_high_clarity", "High Clarity Preset (1440p)"),
            L.tr("settings.share_skip_prompt", "Skip Pre-Share Confirmation"),
        }) + "); "
        "5) " + Bracketed(L.tr("settings.security_privacy", "Security & Privacy")) + " (" +
        BracketedList({
            L.tr("settings.e2ee_default", "Enable E2EE by Default"),
            L.tr("settings.trust_user_ca", "Trust User-Installed CA Certificates"),
            L.tr("settings.e2ee_key", "Preset Room E2EE Passphrase"),
            L.tr("settings.biometric", "Fingerprint / Face Quick Sign-In"),
            L.tr("settings.change_password_link", "Change Login Password"),
        }) + "); "
        "6) " + Bracketed(L.tr("settings.group.copilot_diag", "Copilot & Diagnostics")) + " > " +
        Bracketed(L.tr("settings.ai_copilot", "AI Copilot")) + ": sub-tabs " +
        BracketedList({
            L.tr("settings.ai.chat_config", "Chat Config"),
            L.tr("settings.ai.speech_asr", "Speech & ASR"),
            L.tr("settings.ai.copilot_subtitles", "Copilot & Subtitles"),
        }) + " (permissions: " +
        BracketedList({
            L.tr("settings.ai.allow_actions", "Allow Copilot Meeting Actions"),
            L.tr("settings.ai.allow_account", "Allow Copilot Schedule & Contacts Tools"),
        }) + "); "
        "7) " + Bracketed(L.tr("settings.about_diag", "About & Diagnostics")) + " (" +
        BracketedList({
            L.tr("settings.about.updates", "Version & Updates"),
            L.tr("settings.about.kernel", "C++ Kernel ABI & Capabilities"),
            L.tr("settings.about.evidence", "Recent Diagnostic Evidence"),
        }) + ").");

    lines.push_back(
        "- " + Bracketed(tab_meeting) + " Stage & Controls: "
        "Top bar (title tap-to-copy ID, E2EE shield, raised hands badge, recording pill, clickable QoS pill -> " +
        Bracketed(L.tr("meeting.telemetry", "Network & Media Telemetry")) + ", layout switcher " +
        BracketedList({
            L.tr("meeting.layout_grid", "Grid"),
            L.tr("meeting.layout_speaker", "Speaker"),
            L.tr("meeting.layout_pip", "PiP"),
        }, " / ") + ", " +
        BracketedList({
            L.tr("meeting.landscape", "Landscape"),
            L.tr("meeting.float", "Float"),
            L.tr("meeting.leave", "Leave"),
        }) + "); "
        "Bottom dock has EXACTLY 6 primary buttons: " +
        BracketedList({
            L.tr("meeting.mic", "Mic"),
            L.tr("meeting.audio", "Audio"),
            L.tr("meeting.video", "Video"),
            L.tr("meeting.share", "Share"),
            L.tr("meeting.chat", "Chat"),
            L.tr("meeting.more", "More"),
        }) + " (note: the bottom " + Bracketed(L.tr("meeting.audio", "Audio")) +
        " button ONLY toggles speaker output mute, while " +
        Bracketed(L.tr("meeting.board", "Board")) + " [Whiteboard], " +
        Bracketed(L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes")) + ", and " +
        Bracketed(L.tr("meeting.audio_route_tile", "Audio: <route>")) +
        " are ALL inside the " + Bracketed(L.tr("meeting.more", "More")) + " 3-column grid sheet); "
        "Inside " + Bracketed(L.tr("meeting.more_sheet", "More Meeting Actions")) + ": " +
        BracketedList({
            L.tr("meeting.raise_hand", "Raise Hand"),
            L.tr("meeting.captions", "Show Captions"),
            L.tr("meeting.participants", "Participants"),
            L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes"),
            L.tr("meeting.board", "Board"),
            L.tr("meeting.local_recording", "Local Recording"),
            L.tr("meeting.audio_route_tile", "Audio: <route>"),
            L.tr("meeting.av_statistics", "A/V Statistics"),
            L.tr("meeting.share_protection", "Share Protection"),
            L.tr("meeting.voice_mode", "Voice Mode"),
            L.tr("meeting.pip", "Picture-in-Picture"),
            L.tr("meeting.flip_camera", "Flip Camera"),
            L.tr("meeting.danmaku", "Show Danmaku"),
            L.tr("meeting.polls", "Polls"),
            L.tr("meeting.effects", "Effects"),
            L.tr("meeting.sip_dialpad", "SIP Dialpad"),
            L.tr("meeting.recover_key", "Recover Key"),
            L.tr("meeting.settings", "Meeting Settings"),
        }) + ".");

    lines.push_back(
        "- Copilot Presentation (HarmonyOS): Opens via lobby " +
        Bracketed(L.tr("home.ai_copilot", "AI Copilot")) + " or in-meeting " +
        Bracketed(L.tr("meeting.more", "More")) + " -> " +
        Bracketed(L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes")) + " -> " +
        Bracketed(L.tr("copilot.tab_copilot", "AI Copilot")) + " tab (beside " +
        Bracketed(L.tr("copilot.tab_minutes", "Captions & Minutes")) + ").");

    return JoinLines(lines);
}

std::string BoolLabel(const LabelResolver& L, bool enabled) {
    return L.tr(enabled ? "Enabled" : "Disabled");
}

Json BoolOptions(const LabelResolver& L) {
    return Json::array({
        Json{{"label", L.tr("Enabled")}, {"paramValue", true}},
        Json{{"label", L.tr("Disabled")}, {"paramValue", false}},
    });
}

std::string NormalizeMobileThemeParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "dark") || EqualsIgnoreCase(raw, "obsidian")) {
        return "obsidian";
    }
    if (EqualsIgnoreCase(raw, "teal")) {
        return "teal";
    }
    if (EqualsIgnoreCase(raw, "light") || EqualsIgnoreCase(raw, "business_light")) {
        return "business_light";
    }
    return std::string(raw);
}

std::string NormalizeAndroidCodecParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "H264Hardware") || EqualsIgnoreCase(raw, "h264") ||
        EqualsIgnoreCase(raw, "h.264") || EqualsIgnoreCase(raw, "avc") ||
        EqualsIgnoreCase(raw, "auto")) {
        return "h264";
    }
    if (EqualsIgnoreCase(raw, "HevcPowerSave") || EqualsIgnoreCase(raw, "h265") ||
        EqualsIgnoreCase(raw, "h.265") || EqualsIgnoreCase(raw, "hevc")) {
        return "h265";
    }
    if (EqualsIgnoreCase(raw, "Av1Fallback") || EqualsIgnoreCase(raw, "av1")) {
        return "av1";
    }
    return std::string(raw);
}

std::string NormalizeAndroidAudioRouteParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "SystemDefault") || EqualsIgnoreCase(raw, "system") ||
        EqualsIgnoreCase(raw, "system_default")) {
        return "system";
    }
    if (EqualsIgnoreCase(raw, "Speaker") || EqualsIgnoreCase(raw, "speaker")) {
        return "speaker";
    }
    if (EqualsIgnoreCase(raw, "BluetoothSco") || EqualsIgnoreCase(raw, "bluetooth") ||
        EqualsIgnoreCase(raw, "bluetooth_sco")) {
        return "bluetooth";
    }
    if (EqualsIgnoreCase(raw, "Earpiece") || EqualsIgnoreCase(raw, "earpiece")) {
        return "earpiece";
    }
    return std::string(raw);
}

std::string NormalizeHarmonyAudioRouteParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "system_default") || EqualsIgnoreCase(raw, "system")) {
        return "system";
    }
    if (EqualsIgnoreCase(raw, "bluetooth_sco") || EqualsIgnoreCase(raw, "bluetooth")) {
        return "bluetooth";
    }
    if (EqualsIgnoreCase(raw, "wired") || EqualsIgnoreCase(raw, "wired_headset")) {
        return "wired_headset";
    }
    if (EqualsIgnoreCase(raw, "usb") || EqualsIgnoreCase(raw, "usb_audio")) {
        return "usb_audio";
    }
    return std::string(raw);
}

std::string NormalizeShareQualityParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "Clarity") || EqualsIgnoreCase(raw, "clarity") ||
        EqualsIgnoreCase(raw, "high") || EqualsIgnoreCase(raw, "1440p")) {
        return "1440p";
    }
    if (EqualsIgnoreCase(raw, "Smooth") || EqualsIgnoreCase(raw, "smooth") ||
        EqualsIgnoreCase(raw, "1080p")) {
        return "1080p";
    }
    return std::string(raw);
}

Json BuildDesktopPrefsUiDetails(const Json& payload, const LabelResolver& L) {
    const std::string kSettings = L.tr("Settings");
    const std::string kGeneral = L.tr("General");
    const std::string kVideo = L.tr("Video");
    const std::string kAudio = L.tr("Audio");
    const std::string kSecurity = L.tr("Security");
    const std::string kCopilot = L.tr("Copilot");
    const std::string kPublishingCodec = L.tr("Publishing codec");
    const std::string kReceiveMirror = L.tr("Receive quality & Mirror");
    const std::string kAudioEnhancement = L.tr("Noise Reduction and Audio Enhancement");
    const std::string kE2ee = L.tr("End-to-end encryption (E2EE)");

    Json details = Json::object();
    const auto insertToggle = [&](const char* json_key,
                                  const std::string& path,
                                  const char* param_name) {
        auto it = payload.find(json_key);
        if (it == payload.end() || !it->is_boolean()) {
            return;
        }
        const bool enabled = it->get<bool>();
        details[json_key] = MakeDetailEntry(
            path, BoolLabel(L, enabled), param_name, BoolOptions(L));
    };

    const auto insertChoice = [&](const char* json_key,
                                  const std::string& path,
                                  const char* param_name,
                                  const auto& choices) {
        auto it = payload.find(json_key);
        if (it == payload.end() || !it->is_string()) {
            return;
        }
        const std::string& raw = it->get_ref<const std::string&>();
        details[json_key] = MakeDetailEntry(
            path,
            L.lookupChoiceLabel(choices, raw),
            param_name,
            L.buildChoiceOptionsArray(choices));
    };

    insertChoice("theme", MakeUiPath({kSettings, kGeneral, L.tr("Theme")}), "theme", kDesktopThemeChoices);
    insertChoice("language", MakeUiPath({kSettings, kGeneral, L.tr("Language")}), "language", kDesktopLanguageChoices);
    insertChoice("participantNameDisplay",
                 MakeUiPath({kSettings, kGeneral, L.tr("Participant names in meetings")}),
                 "participant_name_display",
                 kNameDisplayChoices);

    insertToggle("enableCameraOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("Enable camera on joining")}), "enable_camera_on_join");
    insertToggle("enableMicrophoneOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("Enable microphone on joining")}), "enable_microphone_on_join");
    insertToggle("enableSpeakerOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("Use computer audio when joining")}), "enable_speaker_on_join");
    insertToggle("quitOnMainWindowClose", MakeUiPath({kSettings, kGeneral, L.tr("Quit when the main window is closed")}), "quit_on_main_window_close");
    insertToggle("showActiveSpeaker", MakeUiPath({kSettings, kGeneral, L.tr("Show the active speaker")}), "show_active_speaker");
    insertToggle("stayInMeetingWhenLocked", MakeUiPath({kSettings, kGeneral, L.tr("Stay in the meeting when the screen is locked")}), "stay_in_meeting_when_locked");

    insertChoice("screenSharePresentationMode",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Display Mode")}),
                 "screen_share_presentation_mode",
                 kScreenSharePresentationModeChoices);
    insertToggle("screenShareExcludeSelfWindows",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Hide floating toolbars and panels from shared view")}),
                 "screen_share_exclude_self_windows");
    insertToggle("screenShareShowRegionBorder",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Show colored border around shared screen or window")}),
                 "screen_share_show_region_border");
    insertToggle("screenShareAutoCollapseToolbar",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Auto-collapse floating toolbar when idle")}),
                 "screen_share_auto_collapse_toolbar");
    insertToggle("screenShareShowFloatingVideo",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Show floating video window while main window is minimized")}),
                 "screen_share_show_floating_video");
    insertChoice("screenShareFloatingVideoMode",
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Floating Video View")}),
                 "screen_share_floating_video_mode",
                 kScreenShareFloatingVideoModeChoices);

    insertChoice("videoEncoderPreference", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Video encoder")}), "video_encoder_preference", kDesktopVideoEncoderChoices);
    insertChoice("cameraVideoCodec", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Camera codec")}), "camera_video_codec", kDesktopVideoCodecChoices);
    insertChoice("screenShareVideoCodec", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Screen share codec")}), "screen_share_video_codec", kDesktopVideoCodecChoices);
    insertChoice("screenShareResolution", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Screen share resolution")}), "screen_share_resolution", kDesktopScreenShareResChoices);

    if (auto it = payload.find("screenShareFps"); it != payload.end() && it->is_number_integer()) {
        const int fps = it->get<int>();
        details["screenShareFps"] = MakeDetailEntry(
            MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Screen share frame rate")}),
            std::to_string(fps) + " FPS",
            "screen_share_fps");
    }

    insertChoice("receiveResolutionMatch", MakeUiPath({kSettings, kVideo, kReceiveMirror, L.tr("Simulcast resolution matching")}), "receive_resolution_match", kReceiveMatchChoices);
    insertChoice("mirrorMode", MakeUiPath({kSettings, kVideo, kReceiveMirror, L.tr("Mirror Video")}), "mirror_mode", kDesktopMirrorChoices);

    if (payload.contains("videoCaptureWidth") && payload.contains("videoCaptureHeight") &&
        payload["videoCaptureWidth"].is_number_integer() && payload["videoCaptureHeight"].is_number_integer()) {
        const int w = payload["videoCaptureWidth"].get<int>();
        const int h = payload["videoCaptureHeight"].get<int>();
        const int fps = payload.value("videoCaptureFps", 30);
        const std::string res_label = (w <= 0 || h <= 0)
            ? L.tr("Auto")
            : (std::to_string(w) + " x " + std::to_string(h) + " @ " + std::to_string(fps) + " fps");
        details["videoCapture"] = MakeDetailEntry(
            MakeUiPath({kSettings, kVideo, L.tr("Camera"), L.tr("HD Camera Quality")}),
            res_label,
            "video_capture_width / video_capture_height / video_capture_fps");
    }

    insertToggle("pushToTalkWhenMuted", MakeUiPath({kSettings, kAudio, L.tr("Hold Space to temporarily unmute")}), "push_to_talk_when_muted");
    insertToggle("echoCancellation", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Echo cancellation (AEC)")}), "echo_cancellation");
    insertToggle("noiseSuppression", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Noise suppression (ANS)")}), "noise_suppression");
    insertToggle("autoGainControl", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Automatic gain control (AGC)")}), "auto_gain_control");

    insertToggle("quickMeetingsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt quick meetings")}), "quick_meetings_e2ee");
    insertToggle("screenShareE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt screen sharing")}), "screen_share_e2ee");
    insertToggle("meetingDetailsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt meetings joined from meeting details")}), "meeting_details_e2ee");
    insertToggle("allMeetingsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt all meetings")}), "all_meetings_e2ee");

    if (auto it = payload.find("copilotProfileName"); it != payload.end() && it->is_string()) {
        details["copilotProfileName"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, L.tr("Display Name")}),
            it->get_ref<const std::string&>(),
            "copilot_profile_name");
    }
    if (auto it = payload.find("copilotTemperature"); it != payload.end() && it->is_number()) {
        std::ostringstream oss;
        oss.setf(std::ios::fixed);
        oss.precision(2);
        oss << it->get<double>();
        details["copilotTemperature"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, L.tr("Temperature")}),
            oss.str(),
            "copilot_temperature");
    }
    if (auto it = payload.find("copilotMaxContextMessages"); it != payload.end() && it->is_number_integer()) {
        details["copilotMaxContextMessages"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, L.tr("Max Context Messages")}),
            std::to_string(it->get<int>()),
            "copilot_max_context_messages");
    }
    if (auto it = payload.find("copilotSendMeetingContextByDefault"); it != payload.end() && it->is_boolean()) {
        details["copilotSendMeetingContextByDefault"] = MakeDetailEntry(
            "",
            BoolLabel(L, it->get<bool>()),
            "copilot_send_context_by_default");
    }
    return details;
}

Json BuildAndroidPrefsUiDetails(const Json& payload, const LabelResolver& L) {
    const std::string kSettings = L.tr("nav.settings", "Settings");
    const std::string kGeneral = L.tr("settings.general_appearance", "General & Appearance");
    const std::string kAudioVideo = L.tr("settings.audio_video", "Audio & Video");
    const std::string kAudioTab = L.tr("settings.av.audio", "Audio & Devices");
    const std::string kVideoTab = L.tr("settings.av.video", "Video & Encoding");
    const std::string kShareSec = L.tr("settings.sharing_security", "Sharing & Security");
    const std::string kShareTab = L.tr("settings.share_tab", "Screen Sharing");
    const std::string kSecTab = L.tr("settings.security_e2ee", "Security & E2EE");
    const std::string kAi = L.tr("settings.ai_assistant", "AI Assistant");
    const std::string kAiCopilot = L.tr("settings.ai.copilot", "Live Translation & Agent");

    Json details = Json::object();
    const auto insertToggle = [&](const char* json_key,
                                  const std::string& path,
                                  const char* param_name) {
        auto it = payload.find(json_key);
        if (it == payload.end() || !it->is_boolean()) {
            return;
        }
        const bool enabled = it->get<bool>();
        details[json_key] = MakeDetailEntry(
            path, BoolLabel(L, enabled), param_name, BoolOptions(L));
    };

    if (auto it = payload.find("appearance"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeMobileThemeParam(it->get_ref<const std::string&>());
        details["appearance"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.theme", "Appearance Theme (Instant Switch)")}),
            L.lookupChoiceLabel(kMobileThemeChoices, norm),
            "theme",
            L.buildChoiceOptionsArray(kMobileThemeChoices));
    }
    if (auto it = payload.find("audioRoute"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeAndroidAudioRouteParam(it->get_ref<const std::string&>());
        details["audioRoute"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kAudioTab, L.tr("settings.audio_route", "Default audio route")}),
            L.lookupChoiceLabel(kAndroidAudioRouteChoices, norm),
            "audio_route",
            L.buildChoiceOptionsArray(kAndroidAudioRouteChoices));
    }
    if (auto it = payload.find("videoCodec"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeAndroidCodecParam(it->get_ref<const std::string&>());
        details["videoCodec"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.hw_encoder", "Hardware encoder preference")}),
            L.lookupChoiceLabel(kAndroidCodecChoices, norm),
            "camera_video_codec",
            L.buildChoiceOptionsArray(kAndroidCodecChoices));
    }
    if (auto it = payload.find("shareQualityMode"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeShareQualityParam(it->get_ref<const std::string&>());
        details["shareQualityMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kShareSec, kShareTab, L.tr("settings.share_quality", "Screen share quality")}),
            L.lookupChoiceLabel(kMobileShareQualityChoices, norm),
            "screen_share_resolution / screen_share_fps",
            L.buildChoiceOptionsArray(kMobileShareQualityChoices));
    }

    insertToggle("autoMicOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.mic_on_join", "Turn on microphone when joining")}), "enable_microphone_on_join");
    insertToggle("autoCamOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.cam_on_join", "Turn on camera when joining")}), "enable_camera_on_join");
    insertToggle("keepScreenOn", MakeUiPath({kSettings, kGeneral, L.tr("settings.keep_screen_on", "Keep screen on during meeting")}), "keep_screen_on");
    insertToggle("camMirror", MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.mirror_preview", "Mirror local preview")}), "mirror_mode");
    insertToggle("preferFrontCamera", MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.preview_cam", "Preview camera")}), "prefer_front_camera");
    insertToggle("sharePrivacyShield", MakeUiPath({kSettings, kShareSec, kShareTab, L.tr("settings.share_privacy_shield", "Screen share privacy shield")}), "share_privacy_shield");
    insertToggle("e2eeDefault", MakeUiPath({kSettings, kShareSec, kSecTab, L.tr("settings.e2ee_default", "Enable meeting E2EE by default")}), "all_meetings_e2ee");
    insertToggle("copilotAutoCaptions", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.auto_captions", "Auto-enable live voice captions")}), "copilot_auto_captions");
    insertToggle("copilotTranslate", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.bilingual_trans", "Bilingual live translated captions")}), "copilot_translate");
    insertToggle("copilotAutoMinutes", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.auto_minutes", "Auto-extract minutes & action items")}), "copilot_auto_minutes");
    return details;
}

Json BuildHarmonyPrefsUiDetails(const Json& payload, const LabelResolver& L) {
    const std::string kSettings = L.tr("nav.settings", "Settings");
    const std::string kGeneral = L.tr("settings.general_appearance", "General & Appearance");
    const std::string kAudioVideo = L.tr("settings.audio_video", "Audio & Video");
    const std::string kVideoTab = L.tr("settings.av.video", "Video & Encoder");
    const std::string kAudioTab = L.tr("settings.av.audio", "Audio & Recorder");
    const std::string kShare = L.tr("settings.share_privacy", "Share & Privacy");
    const std::string kSec = L.tr("settings.security_privacy", "Security & Privacy");
    const std::string kAi = L.tr("settings.ai_copilot", "AI Copilot");
    const std::string kAiSubtitles = L.tr("settings.ai.copilot_subtitles", "Copilot & Subtitles");

    Json details = Json::object();
    const auto insertToggle = [&](const char* json_key,
                                  const std::string& path,
                                  const char* param_name) {
        auto it = payload.find(json_key);
        if (it == payload.end() || !it->is_boolean()) {
            return;
        }
        const bool enabled = it->get<bool>();
        details[json_key] = MakeDetailEntry(
            path, BoolLabel(L, enabled), param_name, BoolOptions(L));
    };

    if (auto it = payload.find("appearanceMode"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeMobileThemeParam(it->get_ref<const std::string&>());
        details["appearanceMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.theme", "Appearance (Live Hot-Swap)")}),
            L.lookupChoiceLabel(kMobileThemeChoices, norm),
            "theme",
            L.buildChoiceOptionsArray(kMobileThemeChoices));
    }
    if (auto it = payload.find("appLanguage"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["appLanguage"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.language", "App Language")}),
            L.lookupChoiceLabel(kHarmonyLanguageChoices, raw),
            "appLanguage",
            L.buildChoiceOptionsArray(kHarmonyLanguageChoices));
    }
    if (auto it = payload.find("videoEncoderMode"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["videoEncoderMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.encoder_policy", "Encoder Acceleration Policy")}),
            L.lookupChoiceLabel(kHarmonyEncoderModeChoices, raw),
            "videoEncoderMode",
            L.buildChoiceOptionsArray(kHarmonyEncoderModeChoices));
    }
    if (auto it = payload.find("videoCodecPreference"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["videoCodecPreference"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.video_codec", "Preferred Video Codec")}),
            L.lookupChoiceLabel(kHarmonyCodecChoices, raw),
            "camera_video_codec",
            L.buildChoiceOptionsArray(kHarmonyCodecChoices));
    }
    if (auto it = payload.find("audioRoute"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeHarmonyAudioRouteParam(it->get_ref<const std::string&>());
        details["audioRoute"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kAudioTab, L.tr("settings.audio_route", "Audio Output Route")}),
            L.lookupChoiceLabel(kHarmonyAudioRouteChoices, norm),
            "audio_route",
            L.buildChoiceOptionsArray(kHarmonyAudioRouteChoices));
    }
    if (auto it = payload.find("shareQualityMode"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeShareQualityParam(it->get_ref<const std::string&>());
        details["shareQualityMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kShare, L.tr("settings.share_high_clarity", "High Clarity Preset (1440p)")}),
            L.lookupChoiceLabel(kMobileShareQualityChoices, norm),
            "screen_share_resolution / screen_share_fps",
            L.buildChoiceOptionsArray(kMobileShareQualityChoices));
    }

    insertToggle("enableMicrophoneOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.mic_on_join", "Microphone On at Join")}), "enable_microphone_on_join");
    insertToggle("enableCameraOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.cam_on_join", "Camera On at Join")}), "enable_camera_on_join");
    insertToggle("speakerDefaultOn", MakeUiPath({kSettings, kGeneral, L.tr("settings.speaker_default", "Speakerphone by Default")}), "speakerDefaultOn");
    insertToggle("showNetworkHud", MakeUiPath({kSettings, kGeneral, L.tr("settings.show_network_hud", "Show Network QoS HUD")}), "showNetworkHud");
    insertToggle("keepScreenOnInMeeting", MakeUiPath({kSettings, kGeneral, L.tr("settings.keep_screen_on", "Keep Screen On in Meeting")}), "keep_screen_on");
    insertToggle("cameraMirror", MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.mirror_cam", "Mirror Local Camera")}), "mirror_mode");
    insertToggle("preferFrontCamera", MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.prefer_front_cam", "Prefer Front Camera by Default")}), "prefer_front_camera");
    insertToggle("sharePrivacyShield", MakeUiPath({kSettings, kShare, L.tr("settings.share_privacy_shield", "Privacy Window Shield")}), "share_privacy_shield");
    insertToggle("e2eeDefault", MakeUiPath({kSettings, kSec, L.tr("settings.e2ee_default", "Enable E2EE by Default")}), "all_meetings_e2ee");
    insertToggle("copilotAutoCaptions", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.auto_captions", "Auto-Start Captions on Join")}), "copilot_auto_captions");
    insertToggle("copilotTranslateEnabled", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.bilingual_trans", "Live Bilingual Translation")}), "copilot_translate");
    insertToggle("copilotAutoMinutes", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.auto_minutes", "Auto-Generate Minutes on Leave")}), "copilot_auto_minutes");
    insertToggle("copilotAllowActions", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.allow_actions", "Allow Copilot Meeting Actions")}), "copilotAllowActions");
    insertToggle("copilotAllowAccountTools", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.allow_account", "Allow Copilot Schedule & Contacts Tools")}), "copilotAllowAccountTools");
    return details;
}

} // namespace

std::string FormatPreferenceDisplayWithParam(
    std::string_view display_label,
    std::string_view raw_param) {
    const std::string clean_label = Trim(display_label);
    const std::string clean_param = Trim(raw_param);
    if (clean_label.empty()) {
        return clean_param;
    }
    if (clean_param.empty() || EqualsIgnoreCase(clean_label, clean_param)) {
        return clean_label;
    }
    return clean_label + " (" + clean_param + ")";
}

std::string BuildUiNavigationGuidePrompt(
    UiGroundingPlatform platform,
    std::string_view labels_json,
    bool show_console_button) {
    const LabelResolver resolver(labels_json);
    switch (platform) {
    case UiGroundingPlatform::Android:
        return BuildAndroidGuide(resolver);
    case UiGroundingPlatform::HarmonyOS:
        return BuildHarmonyGuide(resolver);
    case UiGroundingPlatform::Desktop:
    default:
        return BuildDesktopGuide(resolver, show_console_button);
    }
}

std::string BuildClientPreferencesUiDetailsJson(
    UiGroundingPlatform platform,
    std::string_view raw_prefs_json,
    std::string_view labels_json) {
    Json payload = Json::parse(raw_prefs_json.begin(), raw_prefs_json.end(), nullptr, false);
    if (!payload.is_object()) {
        return "{}";
    }
    const LabelResolver resolver(labels_json);
    Json details;
    switch (platform) {
    case UiGroundingPlatform::Android:
        details = BuildAndroidPrefsUiDetails(payload, resolver);
        break;
    case UiGroundingPlatform::HarmonyOS:
        details = BuildHarmonyPrefsUiDetails(payload, resolver);
        break;
    case UiGroundingPlatform::Desktop:
    default:
        details = BuildDesktopPrefsUiDetails(payload, resolver);
        break;
    }
    return details.dump(-1, ' ', false, Json::error_handler_t::replace);
}

} // namespace cohavora::agent_core
