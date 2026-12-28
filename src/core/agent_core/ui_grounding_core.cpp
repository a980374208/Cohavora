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

#if !defined(COHAVORA_UI_GROUNDING_ENABLE_DESKTOP) && \
    !defined(COHAVORA_UI_GROUNDING_ENABLE_ANDROID) && \
    !defined(COHAVORA_UI_GROUNDING_ENABLE_HARMONY)
#if defined(__ANDROID__)
#define COHAVORA_UI_GROUNDING_ENABLE_DESKTOP 0
#define COHAVORA_UI_GROUNDING_ENABLE_ANDROID 1
#define COHAVORA_UI_GROUNDING_ENABLE_HARMONY 0
#elif defined(__OHOS__)
#define COHAVORA_UI_GROUNDING_ENABLE_DESKTOP 0
#define COHAVORA_UI_GROUNDING_ENABLE_ANDROID 0
#define COHAVORA_UI_GROUNDING_ENABLE_HARMONY 1
#else
#define COHAVORA_UI_GROUNDING_ENABLE_DESKTOP 1
#define COHAVORA_UI_GROUNDING_ENABLE_ANDROID 1
#define COHAVORA_UI_GROUNDING_ENABLE_HARMONY 1
#endif
#endif

#ifndef COHAVORA_UI_GROUNDING_ENABLE_DESKTOP
#define COHAVORA_UI_GROUNDING_ENABLE_DESKTOP 1
#endif
#ifndef COHAVORA_UI_GROUNDING_ENABLE_ANDROID
#define COHAVORA_UI_GROUNDING_ENABLE_ANDROID 1
#endif
#ifndef COHAVORA_UI_GROUNDING_ENABLE_HARMONY
#define COHAVORA_UI_GROUNDING_ENABLE_HARMONY 1
#endif

namespace cohavora::agent_core {
namespace {

using Json = nlohmann::json;

struct ChoiceEntry {
    const char* param_value;
    const char* label_key;
    const char* default_label;
    bool fixed_literal = false;
};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 4> kDesktopThemeChoices{{
    {"system", "System", "System", false},
    {"light", "Light", "Light", false},
    {"dark", "Dark", "Dark", false},
    {"teal", "Teal", "Teal", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 18> kDesktopLanguageChoices{{
    {"system", "Follow system", "Follow system", false},
    {"zh_CN", "简体中文", "简体中文", true},
    {"en_US", "English", "English", true},
    {"zh_TW", "繁體中文", "繁體中文", true},
    {"ja_JP", "日本語", "日本語", true},
    {"de_DE", "Deutsch", "Deutsch", true},
    {"es_ES", "Español", "Español", true},
    {"fr_FR", "Français", "Français", true},
    {"it_IT", "Italiano", "Italiano", true},
    {"ko_KR", "한국어", "한국어", true},
    {"pt_BR", "Português (Brasil)", "Português (Brasil)", true},
    {"ru_RU", "Русский", "Русский", true},
    {"tr_TR", "Türkçe", "Türkçe", true},
    {"pl_PL", "Polski", "Polski", true},
    {"cs_CZ", "Čeština", "Čeština", true},
    {"ar_SA", "العربية", "العربية", true},
    {"vi_VN", "Tiếng Việt", "Tiếng Việt", true},
    {"id_ID", "Bahasa Indonesia", "Bahasa Indonesia", true},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kNameDisplayChoices{{
    {"auto", "Auto (default)", "Auto (default)", false},
    {"always", "Always show", "Always show", false},
    {"on_hover", "Show on hover", "Show on hover", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kDesktopMirrorChoices{{
    {"off", "Disabled", "Disabled", false},
    {"local_only", "Mirror only my preview", "Mirror only my preview", false},
    {"local_and_remote", "Mirror for all participants", "Mirror for all participants", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 4> kReceiveMatchChoices{{
    {"auto", "Auto (follow layout)", "Auto (follow layout)", false},
    {"up", "Match up (prefer clarity)", "Match up (prefer clarity)", false},
    {"down", "Match down (save bandwidth)", "Match down (save bandwidth)", false},
    {"nearest", "Nearest resolution", "Nearest resolution", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 6> kDesktopVideoEncoderChoices{{
    {"auto", "Auto (prefer hardware)", "Auto (prefer hardware)", false},
    {"software", "Software", "Software", false},
    {"nvenc", "NVIDIA NVENC", "NVIDIA NVENC", true},
    {"qsv", "Intel QSV", "Intel QSV", true},
    {"amf", "AMD AMF", "AMD AMF", true},
    {"vaapi", "VAAPI", "VAAPI", true},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 6> kDesktopVideoCodecChoices{{
    {"auto", "Auto (prefer hardware H.264)", "Auto (prefer hardware H.264)", false},
    {"vp8", "VP8", "VP8", true},
    {"h264", "H.264", "H.264", true},
    {"vp9", "VP9", "VP9", true},
    {"av1", "AV1", "AV1", true},
    {"h265", "H.265", "H.265", true},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 6> kDesktopScreenShareCodecChoices{{
    {"auto", "Auto (prefer hardware H.264 / VP9)", "Auto (prefer hardware H.264 / VP9)", false},
    {"vp8", "VP8", "VP8", true},
    {"h264", "H.264", "H.264", true},
    {"vp9", "VP9", "VP9", true},
    {"av1", "AV1", "AV1", true},
    {"h265", "H.265", "H.265", true},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 7> kVisualEffectBuiltInChoices{{
    {"off", "fx.simple", "Simple", false},
    {"nebula", "fx.nebula", "Nebula", false},
    {"tide", "fx.tide", "Tide", false},
    {"aurora", "fx.aurora", "Aurora", false},
    {"orbit", "fx.orbit", "Orbit", false},
    {"bokeh", "fx.bokeh", "Bokeh", false},
    {"contours", "fx.contours", "Contours", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kDesktopNoiseSuppressionModeChoices{{
    {"off", "Disabled", "Disabled", false},
    {"standard", "Standard (WebRTC APM High)", "Standard (WebRTC APM High)", false},
    {"ai_enhanced", "AI Enhanced (Plugin first, WebRTC VeryHigh fallback)", "AI Enhanced (Plugin first, WebRTC VeryHigh fallback)", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 6> kDesktopScreenShareResChoices{{
    {"auto", "Auto (up to 2K)", "Auto (up to 2K)", false},
    {"720p", "720p", "720p", false},
    {"1080p", "1080p", "1080p", false},
    {"1440p", "1440p (2K)", "1440p (2K)", false},
    {"2160p", "2160p (4K)", "2160p (4K)", false},
    {"native", "Native (up to 4K)", "Native (up to 4K)", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kScreenSharePresentationModeChoices{{
    {"smart", "Smart (Minimize on Shared Monitor)", "Smart (Minimize on Shared Monitor)", false},
    {"floating", "Always Minimize & Float Controls", "Always Minimize & Float Controls", false},
    {"keep", "Keep Main Window", "Keep Main Window", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kScreenShareFloatingVideoModeChoices{{
    {"thumbnail", "Thumbnail Strip", "Thumbnail Strip", false},
    {"speaker", "Active Speaker Only", "Active Speaker Only", false},
    {"hidden", "Hidden", "Hidden", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 4> kMobileThemeChoices{{
    {"system", "theme.system", "Follow system", false},
    {"obsidian", "theme.obsidian", "Obsidian", false},
    {"teal", "theme.teal", "Teal", false},
    {"business_light", "theme.business_light", "Business Light", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kAndroidCodecChoices{{
    {"h264", "android.codec.h264", "MediaCodec H.264 Hardware First", false},
    {"h265", "android.codec.h265", "HEVC (H.265) Power-Saving First", false},
    {"av1", "android.codec.av1", "AV1 / Software Self-Healing Fallback", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 4> kAndroidAudioRouteChoices{{
    {"system", "audio_route.system", "Follow system", false},
    {"speaker", "audio_route.speaker", "Speaker", false},
    {"bluetooth", "audio_route.bluetooth", "Bluetooth headset first", false},
    {"earpiece", "audio_route.earpiece", "Earpiece", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 2> kMobileShareQualityChoices{{
    {"1080p", "share.quality.smooth", "Smooth (1080p 30fps)", false},
    {"1440p", "share.quality.clarity", "Clarity HD (1440p 20fps)", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 6> kHarmonyCodecChoices{{
    {"auto", "harmony.codec.auto", "Auto", false},
    {"h264", "H.264 (AVC)", "H.264 (AVC)", true},
    {"h265", "H.265 (HEVC)", "H.265 (HEVC)", true},
    {"vp8", "harmony.codec.vp8", "VP8", false},
    {"vp9", "harmony.codec.vp9", "VP9", false},
    {"av1", "harmony.codec.av1", "AV1", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kHarmonyAsrEngineModeChoices{{
    {"offline_auto", "harmony.asr.offline", "Offline Multi-Speaker", false},
    {"core_speech", "harmony.asr.system", "System CoreSpeech", false},
    {"whisper", "harmony.asr.whisper", "Whisper HTTP", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 2> kHarmonyAiChatModeChoices{{
    {"agent", "harmony.chat_mode.agent", "Agent Mode", false},
    {"ask", "harmony.chat_mode.ask", "Ask Mode", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kHarmonyCaptionDisplayModeChoices{{
    {"bilingual", "harmony.caption.bilingual", "Bilingual", false},
    {"translated_only", "harmony.caption.translated", "Translated Only", false},
    {"original_only", "harmony.caption.original", "Original Only", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 2> kHarmonyTranslationWorkingModeChoices{{
    {"room_agent_if_available", "harmony.trans_mode.room", "Room Agent Preferred", false},
    {"local_only", "harmony.trans_mode.local", "Local Translation Only", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 3> kHarmonyEncoderModeChoices{{
    {"auto", "harmony.encoder.auto", "Auto", false},
    {"software", "harmony.encoder.software", "Software", false},
    {"ohos_avcodec", "harmony.encoder.ohos_avcodec", "Hardware Only", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 7> kHarmonyAudioRouteChoices{{
    {"system", "audio_route.system", "Follow System", false},
    {"speaker", "audio_route.speaker", "Speaker", false},
    {"earpiece", "audio_route.earpiece", "Earpiece", false},
    {"bluetooth", "audio_route.bluetooth", "Bluetooth", false},
    {"wired_headset", "audio_route.wired", "Wired Headset", false},
    {"nearlink", "audio_route.nearlink", "NearLink", false},
    {"usb_audio", "audio_route.usb", "USB Audio", false},
}};

[[maybe_unused]] constexpr std::array<ChoiceEntry, 18> kHarmonyLanguageChoices{{
    {"system", "Follow System", "Follow System", false},
    {"zh_CN", "简体中文", "简体中文", true},
    {"en_US", "English", "English", true},
    {"zh_TW", "繁體中文", "繁體中文", true},
    {"ja_JP", "日本語", "日本語", true},
    {"de_DE", "Deutsch", "Deutsch", true},
    {"es_ES", "Español", "Español", true},
    {"fr_FR", "Français", "Français", true},
    {"it_IT", "Italiano", "Italiano", true},
    {"ko_KR", "한국어", "한국어", true},
    {"pt_BR", "Português (Brasil)", "Português (Brasil)", true},
    {"ru_RU", "Русский", "Русский", true},
    {"tr_TR", "Türkçe", "Türkçe", true},
    {"pl_PL", "Polski", "Polski", true},
    {"cs_CZ", "Čeština", "Čeština", true},
    {"ar_SA", "العربية", "العربية", true},
    {"vi_VN", "Tiếng Việt", "Tiếng Việt", true},
    {"id_ID", "Bahasa Indonesia", "Bahasa Indonesia", true},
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

[[maybe_unused]] std::string JoinWith(std::initializer_list<std::string> items, std::string_view sep) {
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

[[maybe_unused]] std::string ReplaceAll(std::string text, std::string_view from, std::string_view to) {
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
    if (!param_name.empty()) {
        obj["paramName"] = param_name;
        if (options.is_array() && !options.empty()) {
            obj["options"] = options;
        }
    } else {
        obj["readOnly"] = true;
    }
    return obj;
}

[[maybe_unused]] Json MakeReadOnlyDetailEntry(std::string_view ui_path,
                             std::string_view current_label) {
    return MakeDetailEntry(ui_path, current_label, "");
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
    (void)L;
    (void)platform;
    lines.push_back(
        "Grounding Rule: When explaining how to perform an operation in Cohavora or reporting current client settings, "
        "ALWAYS quote the exact localized menu paths, tab names, button/control labels, and option names below (or in tool 'uiDetails'). "
        "NEVER invent non-existent or removed menu names (e.g., 'User Center', 'Account / Billing', or removed legacy Contacts controls such as 'Group: All', '+ Group', 'Rename Current Group...', 'Delete Current Group'). "
        "NEVER show raw internal enum IDs (such as 'system', 'obsidian', 'business_light', 'light', 'dark', 'teal', 'zh_CN', 'en_US', 'zh_TW', 'ja_JP', 'de_DE', 'es_ES', 'fr_FR', 'it_IT', 'ko_KR', 'pt_BR', 'ru_RU', 'tr_TR', 'pl_PL', 'cs_CZ', 'ar_SA', 'vi_VN', 'id_ID', 'on_hover', 'local_only', 'local_and_remote', 'nvenc', 'qsv', 'amf', 'vaapi', 'ohos_avcodec', 'H264Hardware', 'HevcPowerSave', 'Av1Fallback', 'SystemDefault', 'BluetoothSco', 'wired_headset', 'usb_audio', 'ai_enhanced', 'standard', 'offline_auto', 'core_speech', 'whisper', 'bilingual', 'translated_only', 'original_only', 'room_agent_if_available') "
        "as user-facing UI option labels unless the user explicitly asks for internal parameter values.");

#if COHAVORA_UI_GROUNDING_ENABLE_ANDROID
    if (platform == UiGroundingPlatform::Android) {
        lines.push_back(
            "- Shared Copilot Interaction & Security Rules: "
            "Modes: " + BracketedList({L.tr("copilot.mode.agent", "Agent"), L.tr("copilot.mode.ask", "Ask")}, " vs ") +
            " (write tools in Agent mode pause and show an interactive " +
            BracketedList({L.tr("copilot.action_approve", "Approve"), L.tr("copilot.action_decline", "Decline")}, " / ") +
            " card). "
            "'#' context chips: in-meeting supports #meeting-chat, #transcript, #telemetry, #participants, and #schedule; "
            "pre-meeting lobby ONLY supports #schedule. "
            "'/' slash commands: in-meeting only (/summary, /transcript, /diagnose); always available (/schedule, /prefs, /ask, /agent, /clear). "
            "E2EE meetings block #meeting-chat, #transcript, #telemetry, and #participants context chips until the user taps " +
            Bracketed(L.tr("copilot.e2ee_authorize", "Authorize Context")) + " (tap " +
            Bracketed(L.tr("copilot.e2ee_revoke", "Revoke Authorization")) + " to revoke; #schedule follows directory permission). "
            "Cloud ASR is always disabled during E2EE meetings (Auto mode falls back to system/offline voice). "
            "Supports image attachments and voice dictation (" +
            Bracketed(L.tr("copilot.voice_input", "Voice Input")) + ").");
    }
#endif
#if COHAVORA_UI_GROUNDING_ENABLE_HARMONY
    if (platform == UiGroundingPlatform::HarmonyOS) {
        lines.push_back(
            "- Shared Copilot Interaction & Security Rules: "
            "Modes: " + BracketedList({L.tr("copilot.mode.agent", "Agent"), L.tr("copilot.mode.ask", "Ask")}, " vs ") +
            " (write tools in Agent mode pause and show an interactive " +
            BracketedList({L.tr("copilot.action_approve", "Confirm"), L.tr("copilot.action_decline", "Cancel")}, " / ") +
            " card). "
            "'#' context chips: in-meeting supports #meeting-chat, #transcript, #telemetry, #participants, and #schedule; "
            "pre-meeting lobby ONLY supports #schedule. "
            "'/' slash commands: in-meeting only (/summary, /transcript, /diagnose); always available (/schedule, /prefs, /ask, /agent, /clear). "
            "E2EE meetings block #meeting-chat, #transcript, #telemetry, and #participants context chips until the user taps " +
            Bracketed(L.tr("copilot.e2ee_authorize", "Authorize Context")) + " (tap " +
            Bracketed(L.tr("copilot.e2ee_revoke", "Revoke Authorization")) + " to revoke; #schedule follows directory permission; image attachments remain available). "
            "Cloud ASR is always disabled during E2EE meetings (Auto mode falls back to system/offline voice). "
            "Supports image attachments and voice dictation (" +
            Bracketed(L.tr("copilot.voice_input", "Voice Input")) + ").");
    }
#endif

    lines.push_back(
        "- Shared Contacts & Organization Semantics: "
        "Every new contact requires sending a request; only recipient acceptance creates contacts on both sides. "
        "Organization Tree starts collapsed on Desktop/Web (Android auto-expands when there is a single root department; HarmonyOS auto-expands the first root department when present); expanding reveals next-level departments and permitted inline members. "
        "Under own-department visibility ('own_dept'), ancestor departments appear as navigation nodes with restricted member lists. "
        "Employee No. (auto-assigned on joining an organization, immutable) and Job Title (editable only by the organization founder in the Web Org Admin Console) cannot be edited via user profile tools.");

    lines.push_back(
        "  * Web Org Admin Console (founder controls, aligned with Web Admin): top bar [Settings] opens [Organization settings] with "
        "[Default member visibility], [Show employee numbers, departments, and job titles across departments], and [Organization tree counts] ([Direct child count] / [Total member count]). "
        "Click [Confirm changes] to stage changes, then [Apply and notify clients] to review and [Apply and send update] to save and push live. "
        "Per-department overrides use [Visibility], and member job titles use [Assign departments and edit job title]. "
        "The Web console department tree also starts collapsed; filtering reveals matching branches.");
}

#if COHAVORA_UI_GROUNDING_ENABLE_DESKTOP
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

    lines.push_back(
        "- Sign-In Window (" + Bracketed(L.tr("Cohavora Sign In")) + "): tabs " +
        BracketedList({
            L.tr("Account Sign-In"),
            L.tr("Create Account"),
            L.tr("Guest Access"),
        }, " / ") +
        "; saved session quick card (" + Bracketed(L.tr("Continue")) + "), " +
        BracketedList({
            L.tr("Remember sign-in"),
            L.tr("Sign in automatically"),
        }) +
        "; footer " + Bracketed(L.tr("Server Settings")) + " (" +
        BracketedList({
            L.tr("Meeting service:"),
            L.tr("Registration service:"),
            L.tr("Allow insecure HTTP (debug)"),
        }) + " — off by default; default server URL is https://cohavora.com; HTTPS is required unless explicitly checked or launched with --debug).");

    const std::string account_menu_items = BracketedList({
        L.tr("Personal Profile..."),
        L.tr("Signed-in Devices..."),
        L.tr("Telemetry reports on this device"),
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
        Bracketed(L.tr("Account menu")) + ": " + account_menu_items +
        ", where " + Bracketed(L.tr("Signed-in Devices...")) + " manages active devices and remote sign-out); banners (" +
        BracketedList({L.tr("Return to Meeting"), L.tr("Manage Devices")}) + ", incoming 1v1 call " +
        BracketedList({L.tr("Accept"), L.tr("Decline")}, " / ") + "); command bar (" +
        Bracketed(L.tr("Start Instant Meeting")) + " + 9-digit meeting ID input + " +
        Bracketed(L.tr("Join")) + "); secondary row (" + secondary_actions + "; " +
        Bracketed(L.tr("Schedule Meeting")) + " supports " + Bracketed(L.tr("Meeting Password")) + ", " +
        Bracketed(L.tr("Recurrence")) + ", " + Bracketed(L.tr("Invitees")) +
        " -> " + Bracketed(L.tr("Select Contacts...")) + ", " +
        Bracketed(L.tr("Enable camera on joining")) + " / " +
        Bracketed(L.tr("Enable microphone on joining")) + ", and per-meeting " +
        Bracketed(L.tr("End-to-end encryption (E2EE) for this meeting")) +
        " toggle editable at creation; " + Bracketed(L.tr("All Meetings")) + " opens " +
        Bracketed(L.tr("All Meetings")) + " (" +
        BracketedList({L.tr("Upcoming and Active"), L.tr("My Past Meetings")}, " / ") +
        ") -> " + Bracketed(L.tr("View Details")) + " -> " +
        Bracketed(L.tr("Meeting Details")) + " with post-meeting " +
        BracketedList({L.tr("Chat History"), L.tr("Transcript & Minutes")}) +
        "; default preferences live in " +
        Bracketed(kSettings + " > " + kGeneral + " > " + L.tr("Default Join Preferences")) +
        "); schedule card (" + Bracketed(L.tr("Upcoming Meetings")) + " with " +
        Bracketed(L.tr("Refresh")) + "); bottom " + Bracketed(L.tr("Join Presets")) +
        " strip (Mic / Camera quick toggles, Encryption button opens " +
        Bracketed(kSettings + " > " + kSecurity) + ", " + Bracketed(L.tr("More Settings")) +
        "); closing main window minimizes to tray when " +
        Bracketed(L.tr("Quit when the main window is closed")) +
        " is off, or prompts a quit confirmation dialog when on.");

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
        L.tr("Meeting ID") + " / " + L.tr("Display Name") + " / " +
        Bracketed(L.tr("Meeting Password (Optional)")) + ", " +
        BracketedList({
            L.tr("Enable microphone on joining"),
            L.tr("Enable camera on joining"),
        }, " / ") + ", expandable " +
        Bracketed(L.tr("Encryption / Security Settings")) + " (" +
        Bracketed(L.tr("Require end-to-end encryption for this session")) + ", " +
        Bracketed(L.tr("Encryption key")) + ") & " +
        Bracketed(L.tr("Advanced LiveKit Connection")) + " (" +
        BracketedList({L.tr("Server URL"), L.tr("Custom LiveKit Token")}) + ").");

    const std::string copilot_header_menu = BracketedList({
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
        "); " + Bracketed(L.tr("Conversation History")) + " / " +
        Bracketed(L.tr("Conversations")) + " view (" + copilot_history_actions +
        "; delete prompts confirmation; previous user messages can be edited and resent); model menu (direct model list, " +
        Bracketed(L.tr("Switch Profile")) + " when multiple profiles exist, " + copilot_header_menu +
        "); composer ('+' context chips #meeting-chat/#transcript/#telemetry/#participants/#schedule & " +
        Bracketed(L.tr("Attach image...")) + ", '/' slash commands /summary /transcript /diagnose /schedule /prefs /ask /agent /clear, " +
        Bracketed(L.tr("Dictation")) + " voice input card); write tools pause with Confirm / Cancel card and follow-up suggestion chips appear below replies; "
        "E2EE meetings withhold meeting context until " + Bracketed(L.tr("Allow")) +
        " is clicked on the banner; footer mode/permission menu (" +
        Bracketed(L.tr("Interactive (Agent tools)")) + " vs " +
        Bracketed(L.tr("Ask (Read-only Q&A)")) + "; " +
        BracketedList({
            L.tr("Manual permissions (confirm actions)"),
            L.tr("Confirm all tools (strict)"),
            L.tr("Allow schedule & contacts reading in this chat"),
        }) + ").");

    const std::string settings_tabs = JoinWith({kGeneral, kVideo, kAudio, kSecurity, kCopilot, kAbout}, " | ");
    lines.push_back(
        "- " + Bracketed(kSettings) + " Navigation Tabs (modeless single-instance window — main and meeting windows stay interactive; exact 6 pages, with " +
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
        L.tr("Show live captions"),
        L.tr("Continuously collect WebRTC stats every second"),
        L.tr("Stay in the meeting when the screen is locked"),
        L.tr("Quit when the main window is closed"),
    });
    const std::string share_display_checks = BracketedList({
        L.tr("Exclude Cohavora windows from shared screen"),
        L.tr("Show colored border around shared screen or window"),
        L.tr("Auto-collapse floating toolbar when idle"),
        L.tr("Show floating video window while main window is minimized"),
    });
    const std::string desktop_fx_choices =
        L.joinChoiceLabels(kVisualEffectBuiltInChoices) + " / " + L.tr("fx.custom", "Custom");
    const std::string custom_theme_actions = BracketedList({
        L.tr("Import Theme..."),
        L.tr("Share Code..."),
        L.tr("Local Wallpaper..."),
        L.tr("Clear Custom"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kGeneral) + ": " +
        Bracketed(L.tr("Appearance & Language")) + " (" + Bracketed(L.tr("Theme")) + ": " +
        L.joinChoiceLabels(kDesktopThemeChoices) + " (default: " + L.tr("System") + "); " +
        Bracketed(L.tr("Background effects")) + ": " + desktop_fx_choices + " (default: " + L.tr("fx.simple", "Simple") + "), " +
        custom_theme_actions + " [supports drag-and-drop .cohatheme/image; " +
        Bracketed(L.tr("Local Wallpaper...")) + " includes " +
        BracketedList({L.tr("Pointer repel"), L.tr("Apply Wallpaper")}) + "]; " +
        Bracketed(L.tr("Panel Opacity")) + ": 40%-100%; " +
        Bracketed(L.tr("Enable dynamic background effects in meetings")) + "; " +
        Bracketed(L.tr("Language")) + ": " +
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
    const std::string share_codec_choices = L.joinChoiceLabels(kDesktopScreenShareCodecChoices);
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kVideo) + ": " +
        Bracketed(L.tr("Camera & Preview")) + " (" + Bracketed(L.tr("Camera")) +
        " device selector, " + Bracketed(L.tr("Enable camera on joining")) + ", " +
        Bracketed(L.tr("HD Camera Quality")) + " + resolution, " +
        Bracketed(L.tr("Beauty")) + " -> " + Bracketed(L.tr("Beauty & Video Effects")) +
        " tabs: " + BracketedList({L.tr("Background"), L.tr("Beauty & Reshape"), L.tr("Effect Plugins")}) +
        " [includes filters, 8-dim reshape, and .chvpack import; AI Audio Denoise is under Settings > Audio > Advanced Settings]); " +
        Bracketed(L.tr("Publishing codec")) + " -> " +
        Bracketed(L.tr("Video encoder")) + " (" + L.joinChoiceLabels(kDesktopVideoEncoderChoices) + "), " +
        Bracketed(L.tr("Camera codec")) + " (" + codec_choices + "), " +
        Bracketed(L.tr("Screen share codec")) + " (" + share_codec_choices + "), " +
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
        " (" + audio_enhancements + "; " + Bracketed(L.tr("Noise Suppression Mode")) + ": " +
        L.tr("Standard (WebRTC APM High)") + " / " +
        L.tr("AI Enhanced (Plugin first, WebRTC VeryHigh fallback)") + "; " +
        Bracketed(L.tr("Advanced Settings")) + " -> " + Bracketed(L.tr("AI Audio Denoise")) + ").");

    const std::string e2ee_checks = BracketedList({
        L.tr("Encrypt quick meetings"),
        L.tr("Encrypt screen sharing"),
        L.tr("Encrypt meetings joined from meeting details"),
        L.tr("Encrypt all meetings"),
        L.tr("Save encrypted meeting history locally"),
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
        L.tr("Model Name"),
        L.tr("Refresh Models"),
        L.tr("Reasoning Effort"),
        L.tr("System Prompt"),
    });
    const std::string copilot_adv = BracketedList({
        L.tr("Max Context Messages"),
        L.tr("Temperature"),
        L.tr("Connect Timeout"),
        L.tr("Idle Timeout"),
        L.tr("Custom Headers"),
        L.tr("Persist encrypted API key on this device (DPAPI / Keyring)"),
        L.tr("Save Copilot chat history locally per account"),
        L.tr("Clear Saved History"),
    });
    const std::string copilot_stt = BracketedList({
        L.tr("Speech Source"),
        L.tr("Recognition Protocol"),
        L.tr("Speech Model"),
        L.tr("Recognition Language"),
        L.tr("Recognition Prompt"),
        L.tr("Speech Endpoint URL (HTTP / WSS)"),
        L.tr("Speech API Key"),
        L.tr("Save Key"),
        L.tr("Clear Key"),
        L.tr("Test Connection"),
        L.tr("Auto-Send Pause"),
        L.tr("VAD Threshold"),
        L.tr("VAD Silence Split"),
    });
    const std::string copilot_trans = BracketedList({
        L.tr("Enable local meeting transcription/translation on join"),
        L.tr("Working Mode"),
        L.tr("Caption Style"),
        L.tr("Target Language"),
        L.tr("Reuse existing room Agent captions instead of running local API"),
        L.tr("Include my own microphone speech in local translation"),
        L.tr("Translate captions to target language (uses Copilot model)"),
        L.tr("Translation Profile"),
        L.tr("Translation Model Override"),
        L.tr("Translation Prompt"),
        L.tr("Max Concurrent Streaming Connections"),
        L.tr("Idle Stream Release"),
    });
    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kCopilot) + " (3 sub-tabs): "
        "1) " + Bracketed(L.tr("Models & Chat")) + " (profile toolbar New/Duplicate/Delete; " +
        Bracketed(L.tr("Connection & Model")) + ": " + copilot_conn + "; " +
        Bracketed(L.tr("Advanced Runtime & Privacy")) + ": " + copilot_adv + "); "
        "2) " + Bracketed(L.tr("Speech & Dictation (ASR)")) + " (" + copilot_stt +
        "; endpoint/key fields appear when " + Bracketed(L.tr("Speech Source")) +
        " is Custom Speech Profiles; prompt/VAD live in " +
        Bracketed(L.tr("Advanced Acoustic & Recognition")) + "); "
        "3) " + Bracketed(L.tr("Live Translation & Agent")) + " (" + copilot_trans +
        "; translation profile/model/prompt/concurrency live in " +
        Bracketed(L.tr("Advanced Translation & Streaming")) + ").");

    lines.push_back(
        "  * " + Bracketed(kSettings + " > " + kAbout) + ": version info, " +
        BracketedList({
            L.tr("Check for Updates"),
            L.tr("Download Update"),
            L.tr("Start Installer"),
            L.tr("Save installation package"),
            L.tr("Cancel"),
            L.tr("Diagnostic Logs..."),
        }) + " (Windows shows " + Bracketed(L.tr("Start Installer")) +
        ", Linux shows " + Bracketed(L.tr("Save installation package")) + ").");

    lines.push_back("- In-Meeting Operations:");
    const std::string speaker_layouts = JoinWith({
        L.tr("room:Right member list", "Right member list"),
        L.tr("room:Top member list", "Top member list"),
        L.tr("room:Upper L", "Upper L"),
        L.tr("room:Lower L", "Lower L"),
        L.tr("room:Floating list", "Floating list"),
    }, " / ");
    const std::string per_screen = ReplaceAll(L.tr("room:%1 per screen", "%1 per screen"), "%1", "9/25/49");
    std::string top_bar_extra;
    if (show_console_button) {
        top_bar_extra = "; " + Bracketed(L.tr("Console")) + " / " + Bracketed(L.tr("Simulate")) +
            " (" + Bracketed(L.tr("Simulate Scenario")) + ") chips";
    }
    lines.push_back(
        "  * Top Bar: left status pill (network signal icon — falls back to local connection quality when " +
        Bracketed(L.tr("Continuously collect WebRTC stats every second")) + " is off — -> " +
        Bracketed(L.tr("Meeting Telemetry · Live")) + " with " +
        Bracketed(L.tr("Full Metrics, Export & History...")) + " opening " +
        Bracketed(L.tr("Reports")) + "; Meeting ID click-to-copy; duration timer; E2EE shield); " +
        Bracketed(L.tr("Hands raised")) + " button; active speaker pill; Room Agent status pill (" +
        BracketedList({L.tr("Agent Offline"), L.tr("Local Translating"), L.tr("Agent Online")}, " / ") +
        "; menu: " +
        BracketedList({
            L.tr("Open Transcript & Minutes"),
            L.tr("Act as Room Agent (Broadcast Captions)"),
            L.tr("Translation Target"),
            L.tr("Show live captions"),
            L.tr("Translation & Copilot Settings..."),
        }) + "); " + Bracketed(L.tr("room:Layout", "Layout")) + " popup (" +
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
        Bracketed(L.tr("Screen share frame rate")) + ", " +
        Bracketed(L.tr("Share system audio")) + ", " +
        Bracketed(L.tr("Exclude Cohavora windows from shared screen")) +
        "; active banner: " +
        BracketedList({
            L.tr("Share quality"),
            L.tr("Pause") + "/" + L.tr("Resume"),
            L.tr("Annotate"),
            L.tr("Shared audio"),
            L.tr("room:Stop Control", "Stop Control"),
        }) + "; floating toolbar: " +
        BracketedList({
            L.tr("Mute") + "/" + L.tr("Unmute"),
            L.tr("Start Video") + "/" + L.tr("Stop Video"),
            L.tr("Pause") + "/" + L.tr("Resume"),
            L.tr("New Share"),
            L.tr("Annotate"),
            L.tr("Participants"),
            L.tr("Chat"),
            L.tr("More"),
            L.tr("End Share"),
        }) + ")";
    const std::string more_items = BracketedList({
        L.tr("Raise Hand") + "/" + L.tr("Lower Hand"),
        L.tr("Polls"),
        L.tr("Beauty & Video Effects..."),
        L.tr("Keypad (DTMF)..."),
        L.tr("Local Recording") + " (" + L.tr("Start Local Recording") + ")",
        L.tr("Diagnostic Logs..."),
    });
    std::string more_extra = show_console_button ? (", " + Bracketed(L.tr("Simulate Scenario"))) : std::string();
    lines.push_back(
        "  * Bottom Toolbar: inline danmaku (" +
        Bracketed(L.tr("Send Danmaku")) + ", " +
        Bracketed(L.tr("Show Danmaku")) + "/" + Bracketed(L.tr("Hide Danmaku")) + "); " +
        media_toggles +
        " (click icon to toggle; dropdown arrow or right-click to pick device; hold Space to temporarily unmute); " +
        share_controls + "; " + Bracketed(L.tr("Invite")) + " (" +
        Bracketed(L.tr("Copy Meeting ID Invitation")) + " / " + Bracketed(L.tr("Invite Contacts...")) +
        "); " + Bracketed(L.tr("More")) + " (" + more_items + more_extra + "; DTMF unavailable in E2EE); " +
        Bracketed(L.tr("Participants")) + "; " + Bracketed(L.tr("Chat")) +
        " (text/image/file, " + Bracketed(L.tr("Send to:")) + " " + Bracketed(L.tr("Everyone")) +
        " or private, " + Bracketed(L.tr("Recall")) + " within 120s, " +
        Bracketed(L.tr("Search")) + ", " + Bracketed(L.tr("Export")) + "); " +
        Bracketed(L.tr("Transcript & Minutes")) + " (" +
        BracketedList({L.tr("Live Transcript"), L.tr("Structured Minutes")}) + ", floating caption bar); " +
        Bracketed(L.tr("Whiteboard")) + "; " +
        Bracketed(kCopilot) + "; " + Bracketed(L.tr("Leave Meeting")) + " / " +
        Bracketed(L.tr("End Meeting")) + " (host: " +
        Bracketed(L.tr("Leave Only")) + " / " + Bracketed(L.tr("End for Everyone")) +
        "; participant: " + Bracketed(L.tr("Leave Meeting")) +
        "; closing window or Alt+F4 triggers the same confirmation).");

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
        L.tr("wb:Rectangle", "Rectangle"),
        L.tr("wb:Ellipse", "Ellipse"),
        L.tr("wb:Arrow", "Arrow"),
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
        }, " / ") + "; tools (" + wb_tools + "; " + Bracketed(L.tr("wb:Undo", "Undo")) + "/" +
        Bracketed(L.tr("wb:Redo", "Redo")) + "; text editor: " + Bracketed(L.tr("wbcanvas:Apply text", "Apply text")) +
        " / Ctrl+Enter, " + Bracketed(L.tr("Cancel")) + " / Esc); pages & host controls (" + wb_pages + ").");

    const std::string tile_items =
        Bracketed(L.tr("tile:Lock this view", "Lock this view")) + "/" +
        Bracketed(L.tr("tile:Unlock this view", "Unlock this view")) + ", " +
        Bracketed(L.tr("tile:Stop receiving all other video", "Stop receiving all other video")) + "/" +
        Bracketed(L.tr("tile:Resume receiving other video", "Resume receiving other video")) + ", " +
        Bracketed(L.tr("tile:Open in separate window", "Open in separate window")) + ", " +
        Bracketed(L.tr("tile:Remote control", "Remote control")) + "/" +
        Bracketed(L.tr("tile:End remote control", "End remote control")) + ", " +
        Bracketed(L.tr("Draw on shared screen")) + "/" +
        Bracketed(L.tr("Undo my annotation")) + "/" +
        Bracketed(L.tr("Clear my annotations"));
    lines.push_back(
        "  * Video Stage & Screen View: tile menu " + Bracketed(L.tr("tile:For my layout", "For my layout")) +
        " (" + tile_items + "; per-tile audio/video controls respect track publish permissions; annotation overlay toggles " +
        Bracketed(L.tr("anno:Draw", "Draw")) + "/" + Bracketed(L.tr("anno:Desktop mode", "Desktop mode")) + " via Esc or right-click); floating glass " +
        Bracketed(L.tr("room:Video pages", "Video pages")) +
        " capsule (Wayland/headless falls back inline; Alt+PgUp / Alt+PgDown / Ctrl+G; " + BracketedList({
            L.tr("room:Previous video page", "Previous video page"),
            L.tr("room:Next video page", "Next video page"),
            L.tr("room:Jump to page", "Jump to page"),
        }) + ").");

    return JoinLines(lines);
}
#endif

#if COHAVORA_UI_GROUNDING_ENABLE_ANDROID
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
        "- Sign-In Screen: tabs " +
        BracketedList({
            L.tr("auth.tab_sign_in", "Sign In"),
            L.tr("auth.tab_sign_up", "Sign Up"),
        }, " / ") +
        " (note: NO Guest mode on Android); " +
        BracketedList({
            L.tr("auth.biometric_login", "Fingerprint / Face Sign-In"),
            L.tr("auth.remember_session", "Remember session"),
            L.tr("auth.auto_login", "Auto sign-in"),
        }) +
        "; collapsible " + Bracketed(L.tr("auth.advanced_server", "Advanced Server Settings")) +
        " (" + BracketedList({
            L.tr("auth.server_url", "App Server (REST / WS)"),
            L.tr("auth.reg_server_url", "Registration & Auth Server"),
            L.tr("auth.allow_http", "Allow insecure HTTP (debug)"),
        }) + " — off by default; default server URL is https://cohavora.com).");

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
        }) + " -> " + Bracketed(L.tr("home.wireless_share_sheet", "Wireless Screen Share")) +
        " sheet with " + BracketedList({
            L.tr("home.wireless_share_join", "Join & Share Screen"),
            L.tr("home.wireless_share_quick", "Start Instant Share Meeting"),
        }, " / ") + "); " + Bracketed(L.tr("home.ai_assistant", "AI Assistant")) +
        " entry card (opens " + Bracketed(L.tr("home.lobby_assistant", "Lobby AI Assistant")) +
        " sheet); " + Bracketed(L.tr("home.today_upcoming", "Today & Upcoming")) +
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
        }) + "; passcode-protected meetings prompt for password; incoming 1v1 calls show top banner with " +
        BracketedList({
            L.tr("home.call_accept", "Answer"),
            L.tr("home.call_decline", "Decline"),
        }, " / ") + "). Note: Account password and biometric quick sign-in live under " +
        Bracketed(tab_settings + " > " + L.tr("settings.sharing_security", "Sharing & Security") +
                  " > " + L.tr("settings.security_e2ee", "Security & E2EE")) +
        " (password also accessible from " + Bracketed(tab_settings) + " root profile card -> " +
        Bracketed(L.tr("settings.edit_profile", "Edit profile")) +
        ", NOT from the lobby avatar edit sheet).");

    lines.push_back(
        "- " + Bracketed(tab_contacts) + " Workspace: Top bar (" +
        BracketedList({
            L.tr("contacts.manage_groups", "Manage Groups"),
            L.tr("contacts.refresh", "Refresh"),
            L.tr("contacts.requests", "Contact requests"),
            L.tr("contacts.add_contact_btn", "Add contact"),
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

    const std::string android_fx_choices =
        L.joinChoiceLabels(kVisualEffectBuiltInChoices) + " / " + L.tr("fx.custom", "Custom theme");
    const std::string android_effects_overlay_desc =
        "full-screen split-screen live effects preview (live camera top + 3-tab panel " +
        BracketedList({
            L.tr("meeting.effects_tab_bg", "Background"),
            L.tr("meeting.effects_tab_beauty", "Beauty & Reshape"),
            L.tr("meeting.effects_tab_plugins", "Plugins"),
        }, " / ") + " bottom; " +
        Bracketed(L.tr("effects.compare_hold", "Hold to Compare")) +
        " [in-meeting keeps background protection: " +
        Bracketed(L.tr("effects.compare_active_meeting", "Original preview (background kept)")) +
        "]; clickable AI engine badge: " +
        BracketedList({
            L.tr("effects.ai_ready", "AI Engine Ready"),
            L.tr("effects.ai_downloading", "Downloading models…"),
            L.tr("effects.ai_fallback", "Basic mode (Tap to download)"),
        }, " / ") +
        " for on-demand LiteRT portrait/landmark model pack download; " +
        Bracketed(L.tr("meeting.switch_cam", "Switch camera")) + " and when camera is off " +
        Bracketed(L.tr("effects.enable_cam_preview", "Enable Camera Preview")) + ")";
    lines.push_back(
        "- " + Bracketed(tab_settings) + " Hierarchy (search bar + profile card + 3 groups / 5 pages + sign out with biometric keep/wipe dialog): "
        "1) " + Bracketed(L.tr("settings.group.meeting_prefs", "Meeting Preferences")) + " > " +
        Bracketed(L.tr("settings.general_appearance", "General & Appearance")) + " (" +
        Bracketed(L.tr("settings.theme", "Appearance Theme (Instant Switch)")) + ": " +
        L.joinChoiceLabels(kMobileThemeChoices) + " (default: " + L.tr("theme.system", "Follow system") + "); " +
        Bracketed(L.tr("settings.bg_effects", "Background effects")) + " card: " + android_fx_choices +
        " (default: " + L.tr("fx.simple", "Simple") + "), " + BracketedList({
            L.tr("fx.import_theme", "Import .cohatheme"),
            L.tr("fx.share_code", "Share code"),
            L.tr("fx.clear", "Clear"),
        }, " / ") + ", " +
        Bracketed(L.tr("settings.panel_opacity", "Panel Opacity")) + " 40%-100% (default 72%; disabled/fixed opaque in " +
        L.tr("fx.simple", "Simple") + " mode), " +
        Bracketed(L.tr("settings.bg_idle_power_save", "Background idle power saving")) + "; " +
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
        " [" + BracketedList({
            L.tr("settings.denoise_off", "Off"),
            "RNNoise",
            "GTCRN",
            L.tr("settings.denoise_plugin", "Plugin"),
        }, " / ") + "]" +
        ") | sub-tab " + Bracketed(L.tr("settings.av.video", "Video & Encoding")) + " (" +
        Bracketed(L.tr("settings.cam_preview", "Camera2 local preview check")) + ", " +
        Bracketed(L.tr("settings.beauty", "Beauty")) +
        " -> " + android_effects_overlay_desc + " [LUT filters, fine retouch, up to 2-face reshape], " +
        Bracketed(L.tr("settings.preview_cam", "Preview camera")) + " (" +
        L.tr("settings.cam.front", "Front") + "/" + L.tr("settings.cam.rear", "Rear") + "), " +
        Bracketed(L.tr("settings.mirror_preview", "Mirror local preview")) + ", " +
        Bracketed(L.tr("settings.cam_resolution", "Camera resolution for the next meeting")) +
        " 360p/540p/720p/1080p, " +
        Bracketed(L.tr("settings.hw_encoder", "Hardware encoder preference")) + ": " +
        L.joinChoiceLabels(kAndroidCodecChoices) + ", " +
        Bracketed(L.tr("settings.av.uplink_diag", "Live Audio & Video Uplink Diagnostics")) + ", " +
        Bracketed(L.tr("settings.plugins_section", "Media Plugins & .chvpack Packs")) +
        " [" + Bracketed(L.tr("settings.import_chvpack", "Import .chvpack")) +
        "; optional split plugin APKs .plugin.ai.litert/.plugin.ai.qnn/.plugin.asr auto-load with no separate APK page]); "
        "3) " + Bracketed(L.tr("settings.sharing_security", "Sharing & Security")) + ": sub-tab " +
        Bracketed(L.tr("settings.share_tab", "Screen Sharing")) + " (" +
        BracketedList({
            L.tr("settings.share_privacy_shield", "Screen share privacy shield"),
            L.tr("settings.share_audio", "Share device audio by default"),
            L.tr("settings.share_call_prot", "System call protection during share"),
            L.tr("settings.share_dnd", "System Do Not Disturb during share"),
            L.tr("settings.share_floating", "Cross-app floating control bar"),
            L.tr("settings.share_status_bar", "Status bar crop & privacy mask"),
            L.tr("settings.share_prompt", "Show protection prompt before sharing"),
        }) + ") | sub-tab " + Bracketed(L.tr("settings.security_e2ee", "Security & E2EE")) + " (" +
        BracketedList({
            L.tr("settings.e2ee_default", "Enable meeting E2EE by default"),
            L.tr("settings.e2ee_key", "Meeting shared key (printable ASCII)"),
            L.tr("settings.biometric", "Fingerprint / Face Quick Sign-In"),
            L.tr("settings.change_password", "Change Login Password"),
        }) + "; note: Android Settings UI has NO local encrypted meeting history toggle); "
        "4) " + Bracketed(L.tr("settings.group.ai_collab", "AI & Collaboration")) + " > " +
        Bracketed(L.tr("settings.ai_assistant", "AI Assistant")) + ": sub-tabs " +
        BracketedList({
            L.tr("settings.ai.config", "Models & Chat"),
            L.tr("settings.ai.speech", "Speech & Dictation (ASR)"),
            L.tr("settings.ai.copilot", "Live Translation & Agent"),
        }) + " (multi-profile/provider presets/reasoning/history; permissions live in " +
        Bracketed(L.tr("settings.ai.config", "Models & Chat") + " > " +
                  L.tr("settings.ai.permissions", "Assistant Permissions & Context Boundaries")) + ": " +
        BracketedList({
            L.tr("settings.ai.allow_actions", "Allow executing actions"),
            L.tr("settings.ai.allow_account", "Allow accessing account directory"),
        }) + ", NOT inside the Copilot chat panel; " +
        Bracketed(L.tr("settings.ai.copilot", "Live Translation & Agent")) + " includes " +
        BracketedList({
            L.tr("settings.ai.auto_captions", "Auto-enable live voice captions"),
            L.tr("settings.ai.bilingual_trans", "Bilingual live translated captions"),
            L.tr("settings.ai.auto_minutes", "Auto-extract minutes & action items"),
        }) + "); "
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
        }) + " [host tapping " + Bracketed(L.tr("meeting.leave", "Leave")) +
        " opens " + Bracketed(L.tr("meeting.leave_confirm", "Leave or End Meeting")) +
        ": " + BracketedList({
            L.tr("meeting.end_all", "End Meeting for All"),
            L.tr("meeting.leave_only", "Leave Only"),
            L.tr("meeting.cancel", "Cancel"),
        }, " / ") + "; non-hosts leave immediately]); " +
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
            L.tr("meeting.share_shield", "Share Shield") + "/" + L.tr("meeting.share_controls", "Share Controls"),
            L.tr("meeting.voice_mode", "Voice Mode"),
            L.tr("meeting.pip_tile", "PiP"),
            L.tr("meeting.dtmf", "Keypad (DTMF)"),
            L.tr("meeting.reenter_key", "Re-enter Key"),
            L.tr("meeting.danmaku_send", "Danmaku"),
            L.tr("meeting.danmaku", "Show Danmaku"),
            L.tr("meeting.polls", "Polls"),
            L.tr("meeting.effects", "Effects & Plugins"),
            L.tr("meeting.settings", "Settings"),
        }) + " (after recording, export .wav from the top card; " +
        Bracketed(L.tr("meeting.audio_route_tile", "Audio: ...")) +
        " opens " + Bracketed(L.tr("meeting.audio_picker", "Select Audio Output")) +
        " for this meeting only; conditional tiles: " +
        Bracketed(L.tr("meeting.invite_contacts", "Invite contacts")) + " non-1v1, " +
        Bracketed(L.tr("meeting.reenter_key", "Re-enter Key")) + " E2EE only, " +
        Bracketed(L.tr("meeting.pip_tile", "PiP")) + " when supported, " +
        Bracketed(L.tr("meeting.dtmf", "Keypad (DTMF)")) + " SIP & non-E2EE; " +
        Bracketed(L.tr("meeting.share_controls", "Share Controls")) +
        " adjusts clarity preset during active share — or " +
        Bracketed(L.tr("meeting.share_shield", "Share Shield")) +
        " before share when prompt skipped — plus pause/resume, cross-app annotation, stop share; " +
        Bracketed(L.tr("meeting.effects", "Effects & Plugins")) +
        " opens the same " + android_effects_overlay_desc + "; " +
        Bracketed(L.tr("meeting.qos_sheet", "Live QoS · A/V Diagnostics")) +
        " has 5 tabs: " +
        BracketedList({
            L.tr("meeting.qos_network", "Network"),
            L.tr("meeting.qos_video", "Video"),
            L.tr("meeting.qos_audio", "Audio"),
            L.tr("meeting.qos_diag", "Render & Diag"),
            L.tr("meeting.qos_trace", "Frame Trace"),
        }, " / ") + "); stage corner buttons during share/landscape (" +
        BracketedList({
            L.tr("meeting.remote_control", "Request remote control"),
            L.tr("meeting.annotate_shared", "Annotate on shared screen"),
            L.tr("meeting.landscape", "Switch to landscape"),
        }) + "); " + Bracketed(L.tr("meeting.chat", "Chat")) +
        " supports recipient selector (Everyone/private), message recall, " +
        Bracketed(L.tr("meeting.danmaku_send", "Danmaku")) + ", and attachments; " +
        Bracketed(L.tr("meeting.participants", "Participants")) +
        " includes host controls (mute all/unmute all, per-member mute/spotlight/remove; NO transfer-host or request-camera-on buttons in Android UI); " +
        Bracketed(L.tr("meeting.whiteboard", "Whiteboard")) +
        " has 10 drawing tools and a multi-page indicator pill.");

    lines.push_back(
        "- Copilot Presentation (Android): Opens as a bottom ModalBottomSheet via lobby " +
        Bracketed(L.tr("home.lobby_assistant", "Lobby AI Assistant")) + " or in-meeting " +
        Bracketed(L.tr("meeting.more", "More")) + " -> " +
        Bracketed(L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes")) + " -> " +
        Bracketed(L.tr("copilot.tab_copilot", "AI Copilot")) + " tab (history, follow-up chips; beside " +
        Bracketed(L.tr("copilot.tab_minutes", "Minutes & Captions")) + ").");

    return JoinLines(lines);
}
#endif

#if COHAVORA_UI_GROUNDING_ENABLE_HARMONY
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
        "- Sign-In Screen: tabs " +
        BracketedList({
            L.tr("auth.tab_sign_in", "Sign In"),
            L.tr("auth.tab_register", "Register"),
        }, " / ") +
        " (Guest tab is hidden/disabled in production; default server URL is https://cohavora.com); " +
        BracketedList({
            L.tr("auth.remember", "Remember account"),
            L.tr("auth.auto_login", "Auto sign-in"),
            L.tr("auth.biometric", "Biometric Quick Sign-In"),
        }) +
        "; collapsible " + Bracketed(L.tr("auth.advanced_server", "Advanced Server Configuration")) +
        " (" + BracketedList({
            L.tr("auth.server_url", "Business Server (REST / WS)"),
            L.tr("auth.reg_url", "Registration / Auth Server"),
            L.tr("auth.allow_http", "Allow HTTP Cleartext"),
        }) + " — off by default; Settings has NO server URL or HTTP cleartext toggle after sign-in).");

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
        }) + "); " + Bracketed(L.tr("home.assistant_card", "AI Copilot")) +
        " card (opens " + Bracketed(L.tr("home.lobby_copilot", "Lobby AI Copilot")) +
        "); active-meeting return banner, wireless share sheet, passcode-protected schedule prompt; " +
        Bracketed(L.tr("home.today_upcoming", "Upcoming Schedule")) +
        " and " + Bracketed(L.tr("home.recent_history", "Recent History & Minutes")) + ".");

    lines.push_back(
        "- " + Bracketed(tab_contacts) + " Workspace: Top bar (" +
        BracketedList({
            L.tr("contacts.manage_groups", "Manage Groups"),
            L.tr("contacts.refresh", "Refresh"),
            L.tr("contacts.add", "+ Add"),
        }) +
        "); " + Bracketed(L.tr("contacts.search", "Search name, account, employee ID, department, or title")) +
        " (local + remote " + Bracketed(L.tr("contacts.directory_results", "Directory Search Results")) +
        "); collapsible " + Bracketed(L.tr("contacts.friend_requests", "Friend Requests")) +
        " (" + Bracketed(L.tr("contacts.accept", "Accept")) + " / " +
        Bracketed(L.tr("contacts.reject", "Reject")) + "); " +
        Bracketed(L.tr("contacts.starred", "Starred Contacts")) + " strip; 2 sub-tabs " +
        BracketedList({
            L.tr("contacts.tab_contacts_groups", "Contacts & Groups"),
            L.tr("contacts.tab_org", "Organization"),
        }, " / ") + " (" +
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
            L.tr("contacts.add_friend", "Send Friend Request"),
            L.tr("contacts.remove_contact", "Remove Contact"),
        }) + ").");

    const std::string harmony_fx_choices =
        L.joinChoiceLabels(kVisualEffectBuiltInChoices) + " / " + L.tr("fx.custom", "Custom theme");
    const std::string harmony_effects_overlay_desc =
        "full-screen split-screen live effects preview (live camera top + 4-tab panel " +
        BracketedList({
            L.tr("effects.tab_bg", "Background"),
            L.tr("effects.tab_beauty", "Beauty"),
            L.tr("effects.tab_reshape", "Reshape"),
            L.tr("effects.tab_plugins", "Plugins"),
        }, " / ") + " bottom; " +
        Bracketed(L.tr("effects.tab_bg", "Background")) + " presets: " +
        BracketedList({
            L.tr("effects.vbg_off", "Off"),
            L.tr("effects.vbg_blur", "Blur"),
            L.tr("effects.vbg_studio", "Soft Studio"),
            L.tr("effects.vbg_office", "Warm Office"),
            L.tr("effects.vbg_mint", "Mint Glass"),
        }, " / ") + " + custom image; LUT filters, fine retouch, 8-dim single-face reshape; " +
        Bracketed(L.tr("effects.compare_hold", "Hold to Compare")) +
        " [in-meeting keeps background protection: " +
        Bracketed(L.tr("effects.compare_active_meeting", "Original preview (background kept)")) +
        "]; clickable MindSpore Lite AI engine badge: " +
        BracketedList({
            L.tr("effects.ai_ready", "AI Engine Ready"),
            L.tr("effects.ai_downloading", "Downloading models…"),
            L.tr("effects.ai_fallback", "Basic mode (Tap to download)"),
        }, " / ") +
        " for on-demand vision model pack download; " +
        Bracketed(L.tr("effects.switch_camera", "Switch Camera")) + " and when camera is off/denied " +
        BracketedList({
            L.tr("effects.enable_cam_preview", "Enable Camera Preview"),
            L.tr("effects.grant_cam_preview", "Grant & Preview"),
        }, " / ") + ")";
    lines.push_back(
        "- " + Bracketed(tab_settings) + " Hierarchy (search bar + 7 sub-pages + " +
        Bracketed(L.tr("settings.sign_out", "Sign Out (Clear Encrypted Session)")) + " with biometric keep/wipe dialog): "
        "1) " + Bracketed(L.tr("settings.profile_account", "Profile & Account")) + " (" +
        BracketedList({
            L.tr("home.edit_profile", "Edit Profile"),
            L.tr("settings.open_minutes", "Open AI Minutes History"),
            L.tr("settings.change_password", "Account Security / Change Login Password"),
        }) + "); "
        "2) " + Bracketed(L.tr("settings.group.meeting_media", "Meeting & Media")) + " > " +
        Bracketed(L.tr("settings.general_appearance", "General & Appearance")) + " (" +
        Bracketed(L.tr("settings.theme", "Appearance (Live Hot-Swap)")) + ": " +
        L.joinChoiceLabels(kMobileThemeChoices) + " (default: " + L.tr("theme.system", "Follow system") + "); " +
        Bracketed(L.tr("settings.bg_effects", "Background effects")) + " card: " + harmony_fx_choices +
        " (default: " + L.tr("fx.simple", "Simple") + "), custom .cohatheme import/share code/clear, " +
        Bracketed(L.tr("settings.panel_opacity", "Panel Opacity")) + " 40%-100% (default 72%; disabled/fixed opaque in " +
        L.tr("fx.simple", "Simple") + " mode), " +
        Bracketed(L.tr("settings.bg_idle_power_save", "Background idle power saving")) + "; " +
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
        }) + " [360p/540p/720p/1080p]: " + L.joinChoiceLabels(kHarmonyEncoderModeChoices) + ", " +
        Bracketed(L.tr("settings.video_codec", "Preferred Video Codec")) + ": " +
        L.joinChoiceLabels(kHarmonyCodecChoices) + ", " +
        Bracketed(L.tr("settings.beauty", "Beauty")) + " -> " + harmony_effects_overlay_desc + ") | sub-tab " +
        Bracketed(L.tr("settings.av.audio", "Audio & Recorder")) + " (" +
        Bracketed(L.tr("settings.audio_route", "Audio Output Route")) + ": " +
        L.joinChoiceLabels(kHarmonyAudioRouteChoices) + ", mic level/speaker tone/3s loopback test, DSP NS/AGC/AEC, " +
        Bracketed(L.tr("settings.ai_denoise", "AI Denoise, Plugins & Media Effects")) +
        " [Off/RNNoise/GTCRN/External Plugin + .chvpack], " +
        Bracketed(L.tr("settings.wav_recorder", "Local WAV Recorder & Prejoin Check")) + "); "
        "4) " + Bracketed(L.tr("settings.share_privacy", "Share & Privacy")) + " (" +
        BracketedList({
            L.tr("settings.share_audio", "Capture System Audio"),
            L.tr("settings.share_privacy_shield", "Privacy Window Shield"),
            L.tr("settings.share_call_shield", "Incoming Call Shield"),
            L.tr("settings.share_floating", "Floating Control Bar"),
            L.tr("settings.share_high_clarity", "High Clarity Preset (1440p)"),
            L.tr("settings.share_skip_prompt", "Skip Pre-Share Confirmation"),
        }) + "; note: cross-app system float-ball ACL permissions are disabled in release builds — foreground uses in-app overlay/SubWindow and background falls back to persistent system notification controls); "
        "5) " + Bracketed(L.tr("settings.security_privacy", "Security & Privacy")) + " (" +
        BracketedList({
            L.tr("settings.e2ee_default", "Enable E2EE by Default"),
            L.tr("settings.trust_user_ca", "Trust User-Installed CA Certificates"),
            L.tr("settings.e2ee_key", "Preset Room E2EE Passphrase"),
            L.tr("settings.biometric", "Fingerprint / Face Quick Sign-In"),
            L.tr("settings.change_password_link", "Change Login Password"),
        }) + "; note: HarmonyOS Settings UI has NO local encrypted meeting history toggle); "
        "6) " + Bracketed(L.tr("settings.group.copilot_diag", "Copilot & Diagnostics")) + " > " +
        Bracketed(L.tr("settings.ai_copilot", "AI Copilot")) + ": sub-tabs " +
        BracketedList({
            L.tr("settings.ai.chat_config", "Chat Config"),
            L.tr("settings.ai.speech_asr", "Speech & ASR"),
            L.tr("settings.ai.copilot_subtitles", "Copilot & Subtitles"),
        }) + " (multi-profile/provider presets/reasoning/ASR/VAD/translation; " +
        BracketedList({
            L.tr("settings.ai.voice_mode", "Copilot Voice Input Mode"),
            L.tr("settings.ai.asr_mode", "ASR Engine Mode"),
            L.tr("settings.ai.chat_mode", "Default Copilot Mode"),
            L.tr("settings.ai.caption_mode", "Caption Display Mode"),
            L.tr("settings.ai.trans_mode", "Translation Working Mode"),
            L.tr("settings.ai.include_local_mic", "Include Local Mic in Translation"),
            L.tr("settings.ai.auto_captions", "Auto-Start Captions on Join"),
            L.tr("settings.ai.bilingual_trans", "Live Bilingual Translation"),
            L.tr("settings.ai.auto_minutes", "Auto-Generate Minutes on Leave"),
            L.tr("settings.open_minutes", "Open AI Minutes History"),
            L.tr("settings.ai.clear_history", "Clear Account AI Chat History"),
        }) + "; permissions: " +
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
        Bracketed(L.tr("meeting.telemetry", "Network & Media Telemetry")) +
        " [5 tabs: " + BracketedList({
            L.tr("meeting.qos_network", "Network"),
            L.tr("meeting.qos_video", "Video"),
            L.tr("meeting.qos_audio", "Audio"),
            L.tr("meeting.qos_trace", "Frame Trace"),
            L.tr("meeting.qos_diag", "Render / Diagnostics"),
        }, " / ") + "], layout switcher " +
        BracketedList({
            L.tr("meeting.layout_grid", "Grid"),
            L.tr("meeting.layout_speaker", "Speaker"),
            L.tr("meeting.layout_pip", "PiP"),
        }, " / ") + ", " +
        BracketedList({
            L.tr("meeting.landscape", "Landscape"),
            L.tr("meeting.float", "Float"),
            L.tr("meeting.leave", "Leave"),
        }) + " [" + Bracketed(L.tr("meeting.float", "Float")) +
        " & " + Bracketed(L.tr("meeting.pip", "Picture-in-Picture")) +
        " use ArkUI PiPWindow (displays a custom avatar/name/status placeholder overlay in voice-only or camera-off mode; manual PiP backgrounds the app and returning to the main window automatically dismisses PiP); tapping " + Bracketed(L.tr("meeting.leave", "Leave")) +
        " opens " + Bracketed(L.tr("meeting.leave_title", "Leave Meeting?")) +
        ": " + BracketedList({
            L.tr("meeting.leave_only", "Leave Only"),
            L.tr("meeting.end_all", "End Meeting for All"),
            L.tr("meeting.cancel", "Cancel"),
        }, " / ") + "]); "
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
        Bracketed(L.tr("meeting.board", "Board")) + ", " +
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
            L.tr("meeting.share_protection", "Share Protection") + "/" +
            L.tr("meeting.share_control", "Share Control") + " (switches while sharing)",
            L.tr("meeting.voice_mode", "Voice Mode"),
            L.tr("meeting.pip", "Picture-in-Picture"),
            L.tr("meeting.flip_camera", "Flip Camera") + " (when camera on)",
            L.tr("meeting.danmaku_send", "Danmaku"),
            L.tr("meeting.danmaku", "Show Danmaku"),
            L.tr("meeting.polls", "Polls"),
            L.tr("meeting.effects", "Effects"),
            L.tr("meeting.sip_dialpad", "SIP Dialpad"),
            L.tr("meeting.recover_key", "Recover Key") + " (E2EE only)",
            L.tr("meeting.settings", "Meeting Settings"),
        }) + "; " + Bracketed(L.tr("meeting.effects", "Effects")) +
        " opens the same " + harmony_effects_overlay_desc + "; active local share top pill opens " +
        Bracketed(L.tr("share.active_sheet", "Active Screen Share")) + " (" +
        BracketedList({
            L.tr("share.pause", "Pause Share") + "/" + L.tr("share.resume", "Resume Share"),
            L.tr("share.annotate", "Annotate Screen"),
            L.tr("share.stop", "Stop Sharing"),
        }) + "); remote share stage actions (" +
        BracketedList({
            L.tr("share.rotate", "Rotate"),
            L.tr("share.annotate", "Annotate Screen"),
            L.tr("share.request_control", "Request Control") + "/" +
            L.tr("share.release_control", "Release Control"),
        }) + "); " + Bracketed(L.tr("meeting.chat", "Chat")) +
        " supports private chat, message recall, file attachments, and " +
        Bracketed(L.tr("meeting.danmaku_send", "Danmaku")) + "; " +
        Bracketed(L.tr("meeting.participants", "Participants")) +
        " includes host controls (mute all/unmute all, mute/spotlight/remove); " +
        "annotations have two UIs: local screen-share floating bar (draggable handle, Pen/Highlight/Eraser, 4 colors, Pass-through/Draw toggle, Undo, Clear Mine, Exit, Stop Share) and remote screen-share embedded bottom bar (no handle, 9 tools, 6 colors, 3 widths, Pass-through/Draw, Undo, Clear Mine, Exit); " +
        Bracketed(L.tr("meeting.board", "Board")) +
        " has 11 tools including object move sync, multi-page, PNG export, and host lock.");

    lines.push_back(
        "- Copilot Presentation (HarmonyOS): Opens via lobby " +
        Bracketed(L.tr("home.assistant_card", "AI Copilot")) + " or in-meeting " +
        Bracketed(L.tr("meeting.more", "More")) + " -> " +
        Bracketed(L.tr("meeting.ai_copilot_minutes", "AI Copilot & Minutes")) + " -> " +
        Bracketed(L.tr("copilot.tab_copilot", "AI Copilot")) + " tab (history, follow-up chips; beside " +
        Bracketed(L.tr("copilot.tab_minutes", "Captions & Minutes")) + ").");

    return JoinLines(lines);
}
#endif

[[maybe_unused]] std::string BoolLabel(const LabelResolver& L, bool enabled) {
    return L.tr(enabled ? "Enabled" : "Disabled");
}

[[maybe_unused]] Json BoolOptions(const LabelResolver& L) {
    return Json::array({
        Json{{"label", L.tr("Enabled")}, {"paramValue", true}},
        Json{{"label", L.tr("Disabled")}, {"paramValue", false}},
    });
}

[[maybe_unused]] std::string NormalizeMobileThemeParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "system") || EqualsIgnoreCase(raw, "auto") ||
        EqualsIgnoreCase(raw, "follow_system")) {
        return "system";
    }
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

[[maybe_unused]] std::string NormalizeAndroidCodecParam(std::string_view raw) {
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

[[maybe_unused]] std::string NormalizeAndroidAudioRouteParam(std::string_view raw) {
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

[[maybe_unused]] std::string NormalizeHarmonyAudioRouteParam(std::string_view raw) {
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

[[maybe_unused]] std::string NormalizeShareQualityParam(std::string_view raw) {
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

[[maybe_unused]] std::string NormalizeVisualEffectModeParam(std::string_view raw) {
    if (EqualsIgnoreCase(raw, "simple") || EqualsIgnoreCase(raw, "off")) {
        return "off";
    }
    for (const char* m : {"nebula", "tide", "aurora", "orbit", "bokeh", "contours", "custom"}) {
        if (EqualsIgnoreCase(raw, m)) {
            return m;
        }
    }
    return std::string(raw);
}

[[maybe_unused]] std::string LookupVisualEffectLabel(const LabelResolver& L, std::string_view raw) {
    const std::string norm = NormalizeVisualEffectModeParam(raw);
    if (EqualsIgnoreCase(norm, "custom")) {
        return L.tr("fx.custom", "Custom");
    }
    return L.lookupChoiceLabel(kVisualEffectBuiltInChoices, norm);
}

[[maybe_unused]] std::string NormalizeHarmonyLanguageParam(std::string_view raw) {
    const std::string t = Trim(raw);
    std::string lower;
    lower.reserve(t.size());
    for (unsigned char c : t) {
        lower.push_back(c == '-' ? '_' : static_cast<char>(std::tolower(c)));
    }
    if (lower == "system" || lower == "auto" || lower == "follow_system") return "system";
    if (lower == "zh_tw" || lower == "zh_hant" || lower == "zh_hk" || lower == "zh_mo" || lower.rfind("zh_hant_", 0) == 0) return "zh_TW";
    if (lower == "zh" || lower == "zh_cn" || lower == "zh_sg" || lower == "zh_hans" || lower.rfind("zh_hans_", 0) == 0) return "zh_CN";
    if (lower == "en" || lower == "en_us" || lower.rfind("en_", 0) == 0) return "en_US";
    if (lower == "ja" || lower == "ja_jp") return "ja_JP";
    if (lower == "de" || lower == "de_de") return "de_DE";
    if (lower == "es" || lower == "es_es") return "es_ES";
    if (lower == "fr" || lower == "fr_fr") return "fr_FR";
    if (lower == "it" || lower == "it_it") return "it_IT";
    if (lower == "ko" || lower == "ko_kr") return "ko_KR";
    if (lower == "pt" || lower == "pt_br" || lower.rfind("pt_", 0) == 0) return "pt_BR";
    if (lower == "ru" || lower == "ru_ru") return "ru_RU";
    if (lower == "tr" || lower == "tr_tr") return "tr_TR";
    if (lower == "pl" || lower == "pl_pl") return "pl_PL";
    if (lower == "cs" || lower == "cs_cz") return "cs_CZ";
    if (lower == "ar" || lower == "ar_sa" || lower.rfind("ar_", 0) == 0) return "ar_SA";
    if (lower == "vi" || lower == "vi_vn") return "vi_VN";
    if (lower == "id" || lower == "id_id" || lower == "in" || lower == "in_id") return "id_ID";
    return t;
}

[[maybe_unused]] std::string LookupTranslateTargetLanguageLabel(std::string_view raw) {
    const std::string norm = Trim(raw);
    if (EqualsIgnoreCase(norm, "zh")) return "中文";
    if (EqualsIgnoreCase(norm, "zh-cn") || EqualsIgnoreCase(norm, "zh_cn")) return "简体中文";
    if (EqualsIgnoreCase(norm, "zh-tw") || EqualsIgnoreCase(norm, "zh_tw") || EqualsIgnoreCase(norm, "zh-hant")) return "繁體中文";
    if (EqualsIgnoreCase(norm, "en") || EqualsIgnoreCase(norm, "en-us") || EqualsIgnoreCase(norm, "en_us")) return "English";
    if (EqualsIgnoreCase(norm, "ja") || EqualsIgnoreCase(norm, "ja-jp") || EqualsIgnoreCase(norm, "ja_jp")) return "日本語";
    if (EqualsIgnoreCase(norm, "de") || EqualsIgnoreCase(norm, "de-de") || EqualsIgnoreCase(norm, "de_de")) return "Deutsch";
    if (EqualsIgnoreCase(norm, "es") || EqualsIgnoreCase(norm, "es-es") || EqualsIgnoreCase(norm, "es_es")) return "Español";
    if (EqualsIgnoreCase(norm, "fr") || EqualsIgnoreCase(norm, "fr-fr") || EqualsIgnoreCase(norm, "fr_fr")) return "Français";
    if (EqualsIgnoreCase(norm, "it") || EqualsIgnoreCase(norm, "it-it") || EqualsIgnoreCase(norm, "it_it")) return "Italiano";
    if (EqualsIgnoreCase(norm, "ko") || EqualsIgnoreCase(norm, "ko-kr") || EqualsIgnoreCase(norm, "ko_kr")) return "한국어";
    if (EqualsIgnoreCase(norm, "pt") || EqualsIgnoreCase(norm, "pt-br") || EqualsIgnoreCase(norm, "pt_br")) return "Português (Brasil)";
    if (EqualsIgnoreCase(norm, "ru") || EqualsIgnoreCase(norm, "ru-ru") || EqualsIgnoreCase(norm, "ru_ru")) return "Русский";
    if (EqualsIgnoreCase(norm, "tr") || EqualsIgnoreCase(norm, "tr-tr") || EqualsIgnoreCase(norm, "tr_tr")) return "Türkçe";
    if (EqualsIgnoreCase(norm, "pl") || EqualsIgnoreCase(norm, "pl-pl") || EqualsIgnoreCase(norm, "pl_pl")) return "Polski";
    if (EqualsIgnoreCase(norm, "cs") || EqualsIgnoreCase(norm, "cs-cz") || EqualsIgnoreCase(norm, "cs_cz")) return "Čeština";
    if (EqualsIgnoreCase(norm, "ar") || EqualsIgnoreCase(norm, "ar-sa") || EqualsIgnoreCase(norm, "ar_sa")) return "العربية";
    if (EqualsIgnoreCase(norm, "vi") || EqualsIgnoreCase(norm, "vi-vn") || EqualsIgnoreCase(norm, "vi_vn")) return "Tiếng Việt";
    if (EqualsIgnoreCase(norm, "id") || EqualsIgnoreCase(norm, "id-id") || EqualsIgnoreCase(norm, "id_id") || EqualsIgnoreCase(norm, "in")) return "Bahasa Indonesia";
    return norm;
}

[[maybe_unused]] std::string NormalizeHarmonyEncoderModeParam(const Json& val) {
    if (val.is_number_integer()) {
        switch (val.get<int>()) {
        case 0: return "auto";
        case 1: return "ohos_avcodec";
        case 2: return "software";
        default: return std::to_string(val.get<int>());
        }
    }
    if (!val.is_string()) {
        return {};
    }
    const std::string& raw = val.get_ref<const std::string&>();
    if (EqualsIgnoreCase(raw, "auto")) return "auto";
    if (EqualsIgnoreCase(raw, "hardware") || EqualsIgnoreCase(raw, "hardware_first") ||
        EqualsIgnoreCase(raw, "ohos_avcodec")) {
        return "ohos_avcodec";
    }
    if (EqualsIgnoreCase(raw, "software") || EqualsIgnoreCase(raw, "software_only")) {
        return "software";
    }
    return raw;
}

#if COHAVORA_UI_GROUNDING_ENABLE_DESKTOP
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
                 MakeUiPath({kSettings, kGeneral, L.tr("Screen Sharing Display"), L.tr("Exclude Cohavora windows from shared screen")}),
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

    if (auto it = payload.find("visualEffectMode"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["visualEffectMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("Appearance & Language"), L.tr("Background effects")}),
            LookupVisualEffectLabel(L, raw),
            "visual_effect_mode",
            L.buildChoiceOptionsArray(kVisualEffectBuiltInChoices));
    }
    if (auto it = payload.find("panelOpacityPercent"); it != payload.end() && it->is_number_integer()) {
        const int pct = std::clamp(it->get<int>(), 40, 100);
        details["panelOpacityPercent"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("Appearance & Language"), L.tr("Panel Opacity")}),
            std::to_string(pct) + "%",
            "panel_opacity_percent");
    }
    insertToggle("showDanmaku", MakeUiPath({L.tr("In-Meeting", "In-Meeting"), L.tr("Show Danmaku")}), "show_danmaku");

    insertChoice("videoEncoderPreference", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Video encoder")}), "video_encoder_preference", kDesktopVideoEncoderChoices);
    insertChoice("cameraVideoCodec", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Camera codec")}), "camera_video_codec", kDesktopVideoCodecChoices);
    insertChoice("screenShareVideoCodec", MakeUiPath({kSettings, kVideo, kPublishingCodec, L.tr("Screen share codec")}), "screen_share_video_codec", kDesktopScreenShareCodecChoices);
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
            MakeUiPath({kSettings, kVideo, L.tr("Camera & Preview"), L.tr("HD Camera Quality")}),
            res_label,
            "video_capture_width / video_capture_height / video_capture_fps");
    }

    if (auto it = payload.find("cameraDeviceId"); it != payload.end() && it->is_string()) {
        details["cameraDeviceId"] = MakeDetailEntry(
            MakeUiPath({kSettings, kVideo, L.tr("Camera")}),
            it->get_ref<const std::string&>(),
            "camera_device_id");
    }
    if (auto it = payload.find("microphoneDeviceId"); it != payload.end() && it->is_string()) {
        details["microphoneDeviceId"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudio, L.tr("Microphone")}),
            it->get_ref<const std::string&>(),
            "microphone_device_id");
    }
    if (auto it = payload.find("speakerDeviceId"); it != payload.end() && it->is_string()) {
        details["speakerDeviceId"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudio, L.tr("Speaker")}),
            it->get_ref<const std::string&>(),
            "speaker_device_id");
    }

    insertToggle("pushToTalkWhenMuted", MakeUiPath({kSettings, kAudio, L.tr("Hold Space to temporarily unmute")}), "push_to_talk_when_muted");
    insertToggle("echoCancellation", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Echo cancellation (AEC)")}), "echo_cancellation");
    insertToggle("noiseSuppression", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Noise suppression (ANS)")}), "noise_suppression");
    insertToggle("autoGainControl", MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Automatic gain control (AGC)")}), "auto_gain_control");
    if (auto it = payload.find("audioNoiseSuppressionMode"); it != payload.end() && it->is_string()) {
        std::string norm = it->get_ref<const std::string&>();
        if (EqualsIgnoreCase(norm, "ai") || EqualsIgnoreCase(norm, "ai-enhanced") ||
            EqualsIgnoreCase(norm, "enhanced")) {
            norm = "ai_enhanced";
        } else if (EqualsIgnoreCase(norm, "disabled") || EqualsIgnoreCase(norm, "false") || norm == "0") {
            norm = "off";
        }
        details["audioNoiseSuppressionMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAudio, kAudioEnhancement, L.tr("Noise Suppression Mode")}),
            L.lookupChoiceLabel(kDesktopNoiseSuppressionModeChoices, norm));
    }

    insertToggle("quickMeetingsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt quick meetings")}), "quick_meetings_e2ee");
    insertToggle("screenShareE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt screen sharing")}), "screen_share_e2ee");
    insertToggle("meetingDetailsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt meetings joined from meeting details")}), "meeting_details_e2ee");
    insertToggle("allMeetingsE2ee", MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Encrypt all meetings")}), "all_meetings_e2ee");
    if (auto it = payload.find("persistEncryptedMeetingHistory"); it != payload.end() && it->is_boolean()) {
        details["persistEncryptedMeetingHistory"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kSecurity, kE2ee, L.tr("Save encrypted meeting history locally")}),
            BoolLabel(L, it->get<bool>()));
    }

    const std::string kCopilotModelsTab = L.tr("Models & Chat");
    if (auto it = payload.find("copilotProfileName"); it != payload.end() && it->is_string()) {
        details["copilotProfileName"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, kCopilotModelsTab, L.tr("Display Name")}),
            it->get_ref<const std::string&>(),
            "copilot_profile_name");
    }
    if (auto it = payload.find("copilotTemperature"); it != payload.end() && it->is_number()) {
        std::ostringstream oss;
        oss.setf(std::ios::fixed);
        oss.precision(2);
        oss << it->get<double>();
        details["copilotTemperature"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, kCopilotModelsTab, L.tr("Temperature")}),
            oss.str(),
            "copilot_temperature");
    }
    if (auto it = payload.find("copilotMaxContextMessages"); it != payload.end() && it->is_number_integer()) {
        details["copilotMaxContextMessages"] = MakeDetailEntry(
            MakeUiPath({kSettings, kCopilot, kCopilotModelsTab, L.tr("Max Context Messages")}),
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
#endif

#if COHAVORA_UI_GROUNDING_ENABLE_ANDROID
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
    if (auto it = payload.find("visualEffectMode"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["visualEffectMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.bg_effects", "Background effects")}),
            LookupVisualEffectLabel(L, raw),
            "visual_effect_mode",
            L.buildChoiceOptionsArray(kVisualEffectBuiltInChoices));
    }
    if (auto it = payload.find("panelOpacityPercent"); it != payload.end() && it->is_number_integer()) {
        const int pct = std::clamp(it->get<int>(), 40, 100);
        details["panelOpacityPercent"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.bg_effects", "Background effects"), L.tr("settings.panel_opacity", "Panel Opacity")}),
            std::to_string(pct) + "%",
            "panel_opacity_percent");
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
            MakeUiPath({L.tr("nav.in_meeting", "In Meeting"), L.tr("meeting.share", "Share"), L.tr("settings.share_quality", "Video clarity")}),
            L.lookupChoiceLabel(kMobileShareQualityChoices, norm),
            "screen_share_resolution",
            L.buildChoiceOptionsArray(kMobileShareQualityChoices));
    }

    insertToggle("autoMicOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.mic_on_join", "Turn on microphone when joining")}), "enable_microphone_on_join");
    insertToggle("autoCamOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.cam_on_join", "Turn on camera when joining")}), "enable_camera_on_join");
    insertToggle("keepScreenOn", MakeUiPath({kSettings, kGeneral, L.tr("settings.keep_screen_on", "Keep screen on during meeting")}), "keep_screen_on");
    if (auto it = payload.find("camMirror"); it != payload.end() && it->is_boolean()) {
        const bool enabled = it->get<bool>();
        details["camMirror"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.mirror_preview", "Mirror local preview")}),
            BoolLabel(L, enabled),
            "mirror_mode",
            Json::array({
                Json{{"label", L.tr("Enabled")}, {"paramValue", "local_only"}},
                Json{{"label", L.tr("Disabled")}, {"paramValue", "off"}},
            }));
    }
    if (auto it = payload.find("preferFrontCamera"); it != payload.end() && it->is_boolean()) {
        const bool front = it->get<bool>();
        const std::string front_label = L.tr("settings.cam.front", "Front");
        const std::string rear_label = L.tr("settings.cam.rear", "Rear");
        details["preferFrontCamera"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.preview_cam", "Preview camera")}),
            front ? front_label : rear_label,
            "prefer_front_camera",
            Json::array({
                Json{{"label", front_label}, {"paramValue", true}},
                Json{{"label", rear_label}, {"paramValue", false}},
            }));
    }
    insertToggle("sharePrivacyShield", MakeUiPath({kSettings, kShareSec, kShareTab, L.tr("settings.share_privacy_shield", "Screen share privacy shield")}), "share_privacy_shield");
    insertToggle("e2eeDefault", MakeUiPath({kSettings, kShareSec, kSecTab, L.tr("settings.e2ee_default", "Enable meeting E2EE by default")}), "all_meetings_e2ee");
    insertToggle("copilotAutoCaptions", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.auto_captions", "Auto-enable live voice captions")}), "copilot_auto_captions");
    insertToggle("copilotTranslate", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.bilingual_trans", "Bilingual live translated captions")}), "copilot_translate");
    insertToggle("copilotAutoMinutes", MakeUiPath({kSettings, kAi, kAiCopilot, L.tr("settings.ai.auto_minutes", "Auto-extract minutes & action items")}), "copilot_auto_minutes");
    return details;
}
#endif

#if COHAVORA_UI_GROUNDING_ENABLE_HARMONY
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
    if (auto it = payload.find("visualEffectMode"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["visualEffectMode"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.bg_effects", "Background effects")}),
            LookupVisualEffectLabel(L, raw),
            "visual_effect_mode",
            L.buildChoiceOptionsArray(kVisualEffectBuiltInChoices));
    }
    if (auto it = payload.find("panelOpacityPercent"); it != payload.end() && it->is_number_integer()) {
        const int pct = std::clamp(it->get<int>(), 40, 100);
        details["panelOpacityPercent"] = MakeDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.bg_effects", "Background effects"), L.tr("settings.panel_opacity", "Panel Opacity")}),
            std::to_string(pct) + "%",
            "panel_opacity_percent");
    }
    if (auto it = payload.find("appLanguage"); it != payload.end() && it->is_string()) {
        const std::string norm = NormalizeHarmonyLanguageParam(it->get_ref<const std::string&>());
        details["appLanguage"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.language", "App Language")}),
            L.lookupChoiceLabel(kHarmonyLanguageChoices, norm));
    }
    if (auto it = payload.find("videoEncoderMode"); it != payload.end() &&
        (it->is_string() || it->is_number_integer())) {
        const std::string norm = NormalizeHarmonyEncoderModeParam(*it);
        details["videoEncoderMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.encoder_policy", "Encoder Acceleration Policy")}),
            L.lookupChoiceLabel(kHarmonyEncoderModeChoices, norm));
    }
    if (auto it = payload.find("videoCodecPreference"); it != payload.end() && it->is_string()) {
        const std::string& raw = it->get_ref<const std::string&>();
        details["videoCodecPreference"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.video_codec", "Preferred Video Codec")}),
            L.lookupChoiceLabel(kHarmonyCodecChoices, raw),
            "camera_video_codec",
            L.buildChoiceOptionsArray(kHarmonyCodecChoices));
    }
    if (auto it = payload.find("videoQuality"); it != payload.end() && it->is_string()) {
        details["videoQuality"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.video_quality", "Video Quality Preset")}),
            it->get_ref<const std::string&>());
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
            MakeUiPath({
                L.tr("nav.meeting", "Meeting"),
                L.tr("meeting.more", "More"),
                L.tr("meeting.share_protection", "Share Protection"),
                L.tr("meeting.share_quality", "Quality Preference"),
            }),
            L.lookupChoiceLabel(kMobileShareQualityChoices, norm),
            "screen_share_resolution",
            L.buildChoiceOptionsArray(kMobileShareQualityChoices));
    }

    insertToggle("enableMicrophoneOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.mic_on_join", "Microphone On at Join")}), "enable_microphone_on_join");
    insertToggle("enableCameraOnJoin", MakeUiPath({kSettings, kGeneral, L.tr("settings.cam_on_join", "Camera On at Join")}), "enable_camera_on_join");
    if (auto it = payload.find("speakerDefaultOn"); it != payload.end() && it->is_boolean()) {
        details["speakerDefaultOn"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.speaker_default", "Speakerphone by Default")}),
            BoolLabel(L, it->get<bool>()));
    }
    if (auto it = payload.find("showNetworkHud"); it != payload.end() && it->is_boolean()) {
        details["showNetworkHud"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kGeneral, L.tr("settings.show_network_hud", "Show Network QoS HUD")}),
            BoolLabel(L, it->get<bool>()));
    }
    insertToggle("keepScreenOnInMeeting", MakeUiPath({kSettings, kGeneral, L.tr("settings.keep_screen_on", "Keep Screen On in Meeting")}), "keep_screen_on");
    if (auto it = payload.find("cameraMirror"); it != payload.end() && it->is_boolean()) {
        const bool enabled = it->get<bool>();
        details["cameraMirror"] = MakeDetailEntry(
            MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.mirror_cam", "Mirror Local Camera")}),
            BoolLabel(L, enabled),
            "mirror_mode",
            Json::array({
                Json{{"label", L.tr("Enabled")}, {"paramValue", "local_only"}},
                Json{{"label", L.tr("Disabled")}, {"paramValue", "off"}},
            }));
    }
    insertToggle("preferFrontCamera", MakeUiPath({kSettings, kAudioVideo, kVideoTab, L.tr("settings.prefer_front_cam", "Prefer Front Camera by Default")}), "prefer_front_camera");
    insertToggle("sharePrivacyShield", MakeUiPath({kSettings, kShare, L.tr("settings.share_privacy_shield", "Privacy Window Shield")}), "share_privacy_shield");
    insertToggle("e2eeDefault", MakeUiPath({kSettings, kSec, L.tr("settings.e2ee_default", "Enable E2EE by Default")}), "all_meetings_e2ee");
    insertToggle("copilotAutoCaptions", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.auto_captions", "Auto-Start Captions on Join")}), "copilot_auto_captions");
    insertToggle("copilotTranslateEnabled", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.bilingual_trans", "Live Bilingual Translation")}), "copilot_translate");
    insertToggle("copilotAutoMinutes", MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.auto_minutes", "Auto-Generate Minutes on Leave")}), "copilot_auto_minutes");
    if (auto it = payload.find("copilotAllowActions"); it != payload.end() && it->is_boolean()) {
        details["copilotAllowActions"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.allow_actions", "Allow Copilot Meeting Actions")}),
            BoolLabel(L, it->get<bool>()));
    }
    if (auto it = payload.find("copilotAllowAccountTools"); it != payload.end() && it->is_boolean()) {
        details["copilotAllowAccountTools"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.allow_account", "Allow Copilot Schedule & Contacts Tools")}),
            BoolLabel(L, it->get<bool>()));
    }
    if (auto it = payload.find("asrEngineMode"); it != payload.end() && it->is_string()) {
        details["asrEngineMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, L.tr("settings.ai.speech_asr", "Speech & ASR"), L.tr("settings.ai.asr_mode", "ASR Engine Mode")}),
            L.lookupChoiceLabel(kHarmonyAsrEngineModeChoices, it->get_ref<const std::string&>()));
    }
    if (auto it = payload.find("copilotTranslateTargetLang"); it != payload.end() && it->is_string()) {
        details["copilotTranslateTargetLang"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.translate_lang", "Target Translation Language")}),
            LookupTranslateTargetLanguageLabel(it->get_ref<const std::string&>()));
    }
    if (auto it = payload.find("aiChatMode"); it != payload.end() && it->is_string()) {
        details["aiChatMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.chat_mode", "Default Copilot Mode")}),
            L.lookupChoiceLabel(kHarmonyAiChatModeChoices, it->get_ref<const std::string&>()));
    }
    if (auto it = payload.find("captionDisplayMode"); it != payload.end() && it->is_string()) {
        details["captionDisplayMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.caption_mode", "Caption Display Mode")}),
            L.lookupChoiceLabel(kHarmonyCaptionDisplayModeChoices, it->get_ref<const std::string&>()));
    }
    if (auto it = payload.find("translationWorkingMode"); it != payload.end() && it->is_string()) {
        details["translationWorkingMode"] = MakeReadOnlyDetailEntry(
            MakeUiPath({kSettings, kAi, kAiSubtitles, L.tr("settings.ai.trans_mode", "Translation Working Mode")}),
            L.lookupChoiceLabel(kHarmonyTranslationWorkingModeChoices, it->get_ref<const std::string&>()));
    }
    return details;
}
#endif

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
    (void)show_console_button;
    const LabelResolver resolver(labels_json);
    switch (platform) {
    case UiGroundingPlatform::Android:
#if COHAVORA_UI_GROUNDING_ENABLE_ANDROID
        return BuildAndroidGuide(resolver);
#else
        return {};
#endif
    case UiGroundingPlatform::HarmonyOS:
#if COHAVORA_UI_GROUNDING_ENABLE_HARMONY
        return BuildHarmonyGuide(resolver);
#else
        return {};
#endif
    case UiGroundingPlatform::Desktop:
    default:
#if COHAVORA_UI_GROUNDING_ENABLE_DESKTOP
        return BuildDesktopGuide(resolver, show_console_button);
#else
        return {};
#endif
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
    Json details = Json::object();
    switch (platform) {
    case UiGroundingPlatform::Android:
#if COHAVORA_UI_GROUNDING_ENABLE_ANDROID
        details = BuildAndroidPrefsUiDetails(payload, resolver);
#endif
        break;
    case UiGroundingPlatform::HarmonyOS:
#if COHAVORA_UI_GROUNDING_ENABLE_HARMONY
        details = BuildHarmonyPrefsUiDetails(payload, resolver);
#endif
        break;
    case UiGroundingPlatform::Desktop:
    default:
#if COHAVORA_UI_GROUNDING_ENABLE_DESKTOP
        details = BuildDesktopPrefsUiDetails(payload, resolver);
#endif
        break;
    }
    return details.dump(-1, ' ', false, Json::error_handler_t::replace);
}

} // namespace cohavora::agent_core
