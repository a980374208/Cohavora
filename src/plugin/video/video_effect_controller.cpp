// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/video/video_effect_controller.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/plugin_safe_mode.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace cohavora::plugin {

namespace {

using json = nlohmann::json;

constexpr size_t kMaxImagePathBytes = 1024;
constexpr size_t kMaxLutIdBytes = 256;
constexpr size_t kMaxPluginIdBytes = 128;
constexpr size_t kMaxPluginParamsJsonBytes = 65536;
constexpr size_t kMaxConfigJsonBytes = 131072;

inline float Clamp01Safe(float v, float fallback = 0.0f) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, 0.0f, 1.0f);
}

std::string SanitizeSingleLineString(std::string_view input, size_t max_bytes) {
    std::string out;
    out.reserve(std::min(input.size(), max_bytes));
    for (unsigned char c : input) {
        if (out.size() >= max_bytes) {
            break;
        }
        if (c < 0x20u || c == 0x7Fu) {
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    // Trim leading/trailing ASCII whitespace.
    size_t start = 0;
    while (start < out.size() && std::isspace(static_cast<unsigned char>(out[start]))) {
        ++start;
    }
    size_t end = out.size();
    while (end > start && std::isspace(static_cast<unsigned char>(out[end - 1]))) {
        --end;
    }
    if (start == 0 && end == out.size()) {
        return out;
    }
    return out.substr(start, end - start);
}

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool TryReadFloat(const json& obj, const char* key, float& out_val, std::string* out_err) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return true;
    }
    if (!it->is_number()) {
        if (out_err) {
            *out_err = std::string("Expected number for field '") + key + "'";
        }
        return false;
    }
    const double d = it->get<double>();
    if (!std::isfinite(d)) {
        if (out_err) {
            *out_err = std::string("Non-finite number for field '") + key + "'";
        }
        return false;
    }
    out_val = static_cast<float>(d);
    return true;
}

bool TryReadBool(const json& obj, const char* key, bool& out_val, std::string* out_err) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return true;
    }
    if (!it->is_boolean()) {
        if (out_err) {
            *out_err = std::string("Expected boolean for field '") + key + "'";
        }
        return false;
    }
    out_val = it->get<bool>();
    return true;
}

bool TryReadString(const json& obj, const char* key, std::string& out_val, std::string* out_err) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return true;
    }
    if (!it->is_string()) {
        if (out_err) {
            *out_err = std::string("Expected string for field '") + key + "'";
        }
        return false;
    }
    out_val = it->get<std::string>();
    return true;
}

json MakeFloatProp(
    const char* key,
    const char* path,
    const char* label_key,
    float default_val,
    float min_val,
    float max_val,
    float step_val) {
    return json{
        {"key", key},
        {"path", path},
        {"type", "float"},
        {"label_key", label_key},
        {"default", default_val},
        {"min", min_val},
        {"max", max_val},
        {"step", step_val},
    };
}

} // namespace

const char* VirtualBackgroundModeToString(VirtualBackgroundMode mode) noexcept {
    switch (mode) {
        case VirtualBackgroundMode::Off:
            return "off";
        case VirtualBackgroundMode::Blur:
            return "blur";
        case VirtualBackgroundMode::Image:
            return "image";
        case VirtualBackgroundMode::Plugin:
            return "plugin";
    }
    return "off";
}

bool ParseVirtualBackgroundMode(std::string_view str, VirtualBackgroundMode& out_mode) noexcept {
    const std::string lower = ToLowerAscii(SanitizeSingleLineString(str, 32));
    if (lower == "off" || lower == "none" || lower == "0") {
        out_mode = VirtualBackgroundMode::Off;
        return true;
    }
    if (lower == "blur" || lower == "1") {
        out_mode = VirtualBackgroundMode::Blur;
        return true;
    }
    if (lower == "image" || lower == "img" || lower == "2") {
        out_mode = VirtualBackgroundMode::Image;
        return true;
    }
    if (lower == "plugin" || lower == "external" || lower == "3") {
        out_mode = VirtualBackgroundMode::Plugin;
        return true;
    }
    return false;
}

bool SkinBeautyConfig::IsIdentity(float eps) const noexcept {
    if (!enabled) {
        return true;
    }
    return std::fabs(smooth) <= eps &&
           std::fabs(whiten) <= eps &&
           std::fabs(rosiness) <= eps &&
           std::fabs(sharpen) <= eps &&
           std::fabs(lut_strength) <= eps &&
           std::fabs(backlight) <= eps &&
           std::fabs(under_eye) <= eps &&
           std::fabs(teeth_whiten) <= eps &&
           std::fabs(eye_brighten) <= eps &&
           std::fabs(nasolabial) <= eps;
}

bool SkinBeautyConfig::RequiresSpatialFaceLandmarks(float eps) const noexcept {
    if (!enabled) {
        return false;
    }
    // Global color LUT alone does not require face landmark inference.
    return std::fabs(smooth) > eps ||
           std::fabs(whiten) > eps ||
           std::fabs(rosiness) > eps ||
           std::fabs(sharpen) > eps ||
           std::fabs(backlight) > eps ||
           std::fabs(under_eye) > eps ||
           std::fabs(teeth_whiten) > eps ||
           std::fabs(eye_brighten) > eps ||
           std::fabs(nasolabial) > eps;
}

bool FaceReshapeConfig::IsIdentity(float eps) const noexcept {
    if (!enabled) {
        return true;
    }
    return params.IsIdentity(eps);
}

bool FaceReshapeConfig::operator==(const FaceReshapeConfig& other) const noexcept {
    return enabled == other.enabled &&
           max_faces == other.max_faces &&
           params.slim_face == other.params.slim_face &&
           params.jaw_slim == other.params.jaw_slim &&
           params.chin_length == other.params.chin_length &&
           params.eye_enlarge == other.params.eye_enlarge &&
           params.nose_slim == other.params.nose_slim &&
           params.mouth_width == other.params.mouth_width &&
           params.forehead == other.params.forehead &&
           params.brow_lift == other.params.brow_lift;
}

void VideoEffectConfig::ClampAndNormalize() noexcept {
    schema_version = 1;

    switch (virtual_background.mode) {
        case VirtualBackgroundMode::Off:
        case VirtualBackgroundMode::Blur:
        case VirtualBackgroundMode::Image:
        case VirtualBackgroundMode::Plugin:
            break;
        default:
            virtual_background.mode = VirtualBackgroundMode::Off;
            break;
    }
    virtual_background.blur_strength = Clamp01Safe(virtual_background.blur_strength, 0.65f);
    virtual_background.edge_feather = Clamp01Safe(virtual_background.edge_feather, 0.50f);
    virtual_background.image_path =
        SanitizeSingleLineString(virtual_background.image_path, kMaxImagePathBytes);

    beauty.smooth = Clamp01Safe(beauty.smooth);
    beauty.whiten = Clamp01Safe(beauty.whiten);
    beauty.rosiness = Clamp01Safe(beauty.rosiness);
    beauty.sharpen = Clamp01Safe(beauty.sharpen);
    beauty.lut_strength = Clamp01Safe(beauty.lut_strength);
    beauty.lut_id = SanitizeSingleLineString(beauty.lut_id, kMaxLutIdBytes);
    beauty.backlight = Clamp01Safe(beauty.backlight);
    beauty.under_eye = Clamp01Safe(beauty.under_eye);
    beauty.teeth_whiten = Clamp01Safe(beauty.teeth_whiten);
    beauty.eye_brighten = Clamp01Safe(beauty.eye_brighten);
    beauty.nasolabial = Clamp01Safe(beauty.nasolabial);

    reshape.max_faces = std::clamp(reshape.max_faces, 1u, kMaxReshapeFaces);
    reshape.params.Clamp();

    external_plugin.active_plugin_id =
        SanitizeSingleLineString(external_plugin.active_plugin_id, kMaxPluginIdBytes);
    if (external_plugin.active_plugin_id.empty()) {
        external_plugin.active = false;
    }
    if (external_plugin.plugin_params_json.empty() ||
        external_plugin.plugin_params_json.size() > kMaxPluginParamsJsonBytes) {
        external_plugin.plugin_params_json = "{}";
    } else {
        json parsed = json::parse(external_plugin.plugin_params_json, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            external_plugin.plugin_params_json = "{}";
        } else {
            external_plugin.plugin_params_json = parsed.dump();
        }
    }
}

bool VideoEffectConfig::RequiresPortraitSegmentation() const noexcept {
    return virtual_background.mode == VirtualBackgroundMode::Blur ||
           virtual_background.mode == VirtualBackgroundMode::Image;
}

bool VideoEffectConfig::RequiresFaceLandmarks() const noexcept {
    return beauty.RequiresSpatialFaceLandmarks() || !reshape.IsIdentity();
}

bool VideoEffectConfig::IsExternalPluginActive() const noexcept {
    return external_plugin.active && !external_plugin.active_plugin_id.empty();
}

bool VideoEffectConfig::HasAnyActiveEffect() const noexcept {
    return virtual_background.mode != VirtualBackgroundMode::Off ||
           !beauty.IsIdentity() ||
           !reshape.IsIdentity() ||
           IsExternalPluginActive();
}

VideoEffectConfig VideoEffectController::GetConfig() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

uint64_t VideoEffectController::GetRevision() const noexcept {
    return revision_.load(std::memory_order_acquire);
}

bool VideoEffectController::IsDirtyComparedTo(uint64_t last_saved_revision) const noexcept {
    return GetRevision() != last_saved_revision;
}

bool VideoEffectController::ApplyLocked(
    VideoEffectConfig candidate,
    ChangeCallback& out_cb,
    uint64_t& out_rev) {
    candidate.ClampAndNormalize();
    if (candidate == config_) {
        return false;
    }
    config_ = std::move(candidate);
    out_rev = revision_.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    out_cb = change_callback_;
    return true;
}

bool VideoEffectController::SetConfig(const VideoEffectConfig& config) {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        changed = ApplyLocked(config, cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::SetConfigJson(std::string_view json_str, std::string* out_error) {
    if (json_str.empty() || json_str.size() > kMaxConfigJsonBytes) {
        if (out_error) {
            *out_error = "Config JSON is empty or exceeds size limit";
        }
        return false;
    }

    const json root = json::parse(json_str, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        if (out_error) {
            *out_error = "Invalid JSON object";
        }
        return false;
    }

    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;

        if (auto vb_it = root.find("virtual_background"); vb_it != root.end()) {
            if (!vb_it->is_object()) {
                if (out_error) {
                    *out_error = "'virtual_background' must be an object";
                }
                return false;
            }
            const json& vb = *vb_it;
            if (auto mode_it = vb.find("mode"); mode_it != vb.end()) {
                if (mode_it->is_string()) {
                    VirtualBackgroundMode parsed_mode = VirtualBackgroundMode::Off;
                    if (!ParseVirtualBackgroundMode(mode_it->get<std::string>(), parsed_mode)) {
                        if (out_error) {
                            *out_error = "Invalid virtual_background.mode";
                        }
                        return false;
                    }
                    candidate.virtual_background.mode = parsed_mode;
                } else if (mode_it->is_number_integer()) {
                    const int32_t m = mode_it->get<int32_t>();
                    if (m < static_cast<int32_t>(VirtualBackgroundMode::Off) ||
                        m > static_cast<int32_t>(VirtualBackgroundMode::Plugin)) {
                        if (out_error) {
                            *out_error = "Out-of-range virtual_background.mode";
                        }
                        return false;
                    }
                    candidate.virtual_background.mode = static_cast<VirtualBackgroundMode>(m);
                } else {
                    if (out_error) {
                        *out_error = "virtual_background.mode must be string or integer";
                    }
                    return false;
                }
            }
            if (!TryReadFloat(vb, "blur_strength", candidate.virtual_background.blur_strength, out_error) ||
                !TryReadString(vb, "image_path", candidate.virtual_background.image_path, out_error) ||
                !TryReadFloat(vb, "edge_feather", candidate.virtual_background.edge_feather, out_error)) {
                return false;
            }
        }

        if (auto b_it = root.find("beauty"); b_it != root.end()) {
            if (!b_it->is_object()) {
                if (out_error) {
                    *out_error = "'beauty' must be an object";
                }
                return false;
            }
            const json& b = *b_it;
            if (!TryReadBool(b, "enabled", candidate.beauty.enabled, out_error) ||
                !TryReadFloat(b, "smooth", candidate.beauty.smooth, out_error) ||
                !TryReadFloat(b, "whiten", candidate.beauty.whiten, out_error) ||
                !TryReadFloat(b, "rosiness", candidate.beauty.rosiness, out_error) ||
                !TryReadFloat(b, "sharpen", candidate.beauty.sharpen, out_error) ||
                !TryReadFloat(b, "lut_strength", candidate.beauty.lut_strength, out_error) ||
                !TryReadString(b, "lut_id", candidate.beauty.lut_id, out_error) ||
                !TryReadFloat(b, "backlight", candidate.beauty.backlight, out_error) ||
                !TryReadFloat(b, "under_eye", candidate.beauty.under_eye, out_error) ||
                !TryReadFloat(b, "teeth_whiten", candidate.beauty.teeth_whiten, out_error) ||
                !TryReadFloat(b, "eye_brighten", candidate.beauty.eye_brighten, out_error) ||
                !TryReadFloat(b, "nasolabial", candidate.beauty.nasolabial, out_error)) {
                return false;
            }
            if (!b.contains("enabled") &&
                (candidate.beauty.smooth > 1e-4f ||
                 candidate.beauty.whiten > 1e-4f ||
                 candidate.beauty.rosiness > 1e-4f ||
                 candidate.beauty.sharpen > 1e-4f ||
                 candidate.beauty.lut_strength > 1e-4f ||
                 candidate.beauty.backlight > 1e-4f ||
                 candidate.beauty.under_eye > 1e-4f ||
                 candidate.beauty.teeth_whiten > 1e-4f ||
                 candidate.beauty.eye_brighten > 1e-4f ||
                 candidate.beauty.nasolabial > 1e-4f)) {
                candidate.beauty.enabled = true;
            }
        }

        if (auto r_it = root.find("reshape"); r_it != root.end()) {
            if (!r_it->is_object()) {
                if (out_error) {
                    *out_error = "'reshape' must be an object";
                }
                return false;
            }
            const json& r = *r_it;
            if (!TryReadBool(r, "enabled", candidate.reshape.enabled, out_error)) {
                return false;
            }
            if (auto mf_it = r.find("max_faces"); mf_it != r.end()) {
                if (!mf_it->is_number_integer()) {
                    if (out_error) {
                        *out_error = "Expected integer for field 'max_faces'";
                    }
                    return false;
                }
                const int64_t mf = mf_it->get<int64_t>();
                candidate.reshape.max_faces = static_cast<uint32_t>(
                    std::clamp<int64_t>(mf, 1, static_cast<int64_t>(kMaxReshapeFaces)));
            }

            if (!TryReadFloat(r, "face_slim", candidate.reshape.params.slim_face, out_error) ||
                !TryReadFloat(r, "slim_face", candidate.reshape.params.slim_face, out_error) ||
                !TryReadFloat(r, "v_face", candidate.reshape.params.jaw_slim, out_error) ||
                !TryReadFloat(r, "jaw_slim", candidate.reshape.params.jaw_slim, out_error) ||
                !TryReadFloat(r, "chin_length", candidate.reshape.params.chin_length, out_error) ||
                !TryReadFloat(r, "eye_enlarge", candidate.reshape.params.eye_enlarge, out_error) ||
                !TryReadFloat(r, "nose_slim", candidate.reshape.params.nose_slim, out_error) ||
                !TryReadFloat(r, "mouth_size", candidate.reshape.params.mouth_width, out_error) ||
                !TryReadFloat(r, "mouth_width", candidate.reshape.params.mouth_width, out_error) ||
                !TryReadFloat(r, "forehead", candidate.reshape.params.forehead, out_error) ||
                !TryReadFloat(r, "brow_lift", candidate.reshape.params.brow_lift, out_error)) {
                return false;
            }
            if (!r.contains("enabled") && !candidate.reshape.params.IsIdentity()) {
                candidate.reshape.enabled = true;
            }
        }

        if (auto p_it = root.find("external_plugin"); p_it != root.end()) {
            if (!p_it->is_object()) {
                if (out_error) {
                    *out_error = "'external_plugin' must be an object";
                }
                return false;
            }
            const json& p = *p_it;
            if (!TryReadString(p, "active_plugin_id", candidate.external_plugin.active_plugin_id, out_error) ||
                !TryReadBool(p, "active", candidate.external_plugin.active, out_error)) {
                return false;
            }
            if (auto pp_it = p.find("plugin_params"); pp_it != p.end()) {
                if (!pp_it->is_object()) {
                    if (out_error) {
                        *out_error = "'external_plugin.plugin_params' must be an object";
                    }
                    return false;
                }
                candidate.external_plugin.plugin_params_json = pp_it->dump();
            } else if (auto pps_it = p.find("plugin_params_json"); pps_it != p.end()) {
                if (!pps_it->is_string()) {
                    if (out_error) {
                        *out_error = "'external_plugin.plugin_params_json' must be a string";
                    }
                    return false;
                }
                const json parsed_params = json::parse(pps_it->get<std::string>(), nullptr, false);
                if (parsed_params.is_discarded() || !parsed_params.is_object()) {
                    if (out_error) {
                        *out_error = "'external_plugin.plugin_params_json' must be a valid JSON object";
                    }
                    return false;
                }
                candidate.external_plugin.plugin_params_json = parsed_params.dump();
            }
        }

        if (e2ee_required_.load(std::memory_order_acquire) &&
            candidate.external_plugin.active &&
            !candidate.external_plugin.active_plugin_id.empty()) {
            const auto catalog = PluginHost::Instance().ListCatalog();
            bool is_builtin = false;
            bool is_signed = false;
            for (const auto& entry : catalog) {
                if (entry.plugin_id == candidate.external_plugin.active_plugin_id) {
                    is_builtin = entry.is_builtin;
                    is_signed = entry.is_signed_verified;
                    break;
                }
            }
            if (PluginSafeMode::Instance().CheckAdmission(
                    candidate.external_plugin.active_plugin_id,
                    is_builtin,
                    is_signed,
                    true) != COHAVORA_PLUGIN_OK) {
                if (out_error) {
                    *out_error = "e2ee_blocks_untrusted_external_plugin";
                }
                return false;
            }
        }

        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }

    if (changed && cb) {
        cb(snapshot, rev);
    }
    return true;
}

std::string VideoEffectController::GetConfigJson() const {
    const VideoEffectConfig cfg = GetConfig();
    json plugin_params = json::parse(cfg.external_plugin.plugin_params_json, nullptr, false);
    if (plugin_params.is_discarded() || !plugin_params.is_object()) {
        plugin_params = json::object();
    }

    const json out = {
        {"schema_version", cfg.schema_version},
        {"virtual_background", {
            {"mode", VirtualBackgroundModeToString(cfg.virtual_background.mode)},
            {"blur_strength", cfg.virtual_background.blur_strength},
            {"image_path", cfg.virtual_background.image_path},
            {"edge_feather", cfg.virtual_background.edge_feather},
        }},
        {"beauty", {
            {"enabled", cfg.beauty.enabled},
            {"smooth", cfg.beauty.smooth},
            {"whiten", cfg.beauty.whiten},
            {"rosiness", cfg.beauty.rosiness},
            {"sharpen", cfg.beauty.sharpen},
            {"lut_strength", cfg.beauty.lut_strength},
            {"lut_id", cfg.beauty.lut_id},
            {"backlight", cfg.beauty.backlight},
            {"under_eye", cfg.beauty.under_eye},
            {"teeth_whiten", cfg.beauty.teeth_whiten},
            {"eye_brighten", cfg.beauty.eye_brighten},
            {"nasolabial", cfg.beauty.nasolabial},
        }},
        {"reshape", {
            {"enabled", cfg.reshape.enabled},
            {"max_faces", cfg.reshape.max_faces},
            {"slim_face", cfg.reshape.params.slim_face},
            {"jaw_slim", cfg.reshape.params.jaw_slim},
            {"chin_length", cfg.reshape.params.chin_length},
            {"eye_enlarge", cfg.reshape.params.eye_enlarge},
            {"nose_slim", cfg.reshape.params.nose_slim},
            {"mouth_width", cfg.reshape.params.mouth_width},
            {"forehead", cfg.reshape.params.forehead},
            {"brow_lift", cfg.reshape.params.brow_lift},
        }},
        {"external_plugin", {
            {"active_plugin_id", cfg.external_plugin.active_plugin_id},
            {"active", cfg.external_plugin.active},
            {"plugin_params", std::move(plugin_params)},
        }},
    };
    return out.dump();
}

bool VideoEffectController::SetVirtualBackgroundMode(VirtualBackgroundMode mode) {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.virtual_background.mode = mode;
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::SetVirtualBackgroundBlur(float strength) {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.virtual_background.blur_strength = strength;
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::SetVirtualBackgroundImage(std::string_view image_path) {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.virtual_background.image_path = std::string(image_path);
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::SetActiveExternalPlugin(
    std::string_view plugin_id,
    bool active,
    bool e2ee_required,
    bool plugin_is_signed_trusted,
    std::string* out_error) {
    const std::string sanitized_id = SanitizeSingleLineString(plugin_id, kMaxPluginIdBytes);
    if (active && sanitized_id.empty()) {
        if (out_error) {
            *out_error = "Plugin ID must not be empty when activating";
        }
        return false;
    }
    if (active && e2ee_required && !plugin_is_signed_trusted) {
        if (out_error) {
            *out_error = "Unsigned or untrusted external plugin blocked in E2EE-required meeting";
        }
        return false;
    }

    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        if (active) {
            candidate.external_plugin.active_plugin_id = sanitized_id;
            candidate.external_plugin.active = true;
        } else {
            if (sanitized_id.empty() || sanitized_id == candidate.external_plugin.active_plugin_id) {
                candidate.external_plugin.active = false;
                if (sanitized_id.empty()) {
                    candidate.external_plugin.active_plugin_id.clear();
                }
                if (candidate.virtual_background.mode == VirtualBackgroundMode::Plugin) {
                    candidate.virtual_background.mode = VirtualBackgroundMode::Off;
                }
            }
        }
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return true;
}

bool VideoEffectController::UpdateExternalPluginParamsJson(
    std::string_view params_json,
    std::string* out_error) {
    if (params_json.empty() || params_json.size() > kMaxPluginParamsJsonBytes) {
        if (out_error) {
            *out_error = "External plugin params JSON is empty or exceeds size limit";
        }
        return false;
    }
    const json parsed = json::parse(params_json, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        if (out_error) {
            *out_error = "External plugin params must be a valid JSON object";
        }
        return false;
    }

    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.external_plugin.plugin_params_json = parsed.dump();
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return true;
}

bool VideoEffectController::ResetBeauty() {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.beauty = SkinBeautyConfig{};
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::ResetReshape() {
    ChangeCallback cb;
    uint64_t rev = 0;
    VideoEffectConfig snapshot;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        VideoEffectConfig candidate = config_;
        candidate.reshape = FaceReshapeConfig{};
        changed = ApplyLocked(std::move(candidate), cb, rev);
        if (changed && cb) {
            snapshot = config_;
        }
    }
    if (changed && cb) {
        cb(snapshot, rev);
    }
    return changed;
}

bool VideoEffectController::ResetAll() {
    return SetConfig(VideoEffectConfig{});
}

std::string VideoEffectController::ExportPropertiesSchemaJson(
    std::string_view external_plugin_schema_json) const {
    json vb_props = json::array();
    vb_props.push_back(json{
        {"key", "mode"},
        {"path", "virtual_background.mode"},
        {"type", "enum"},
        {"label_key", "effect.virtual_bg.mode"},
        {"default", "off"},
        {"options", json::array({
            json{{"value", "off"}, {"label_key", "effect.virtual_bg.mode.off"}},
            json{{"value", "blur"}, {"label_key", "effect.virtual_bg.mode.blur"}},
            json{{"value", "image"}, {"label_key", "effect.virtual_bg.mode.image"}},
            json{{"value", "plugin"}, {"label_key", "effect.virtual_bg.mode.plugin"}},
        })},
    });
    json blur_prop = MakeFloatProp(
        "blur_strength", "virtual_background.blur_strength", "effect.virtual_bg.blur_strength",
        0.65f, 0.0f, 1.0f, 0.05f);
    blur_prop["visible_when"] = json{{"path", "virtual_background.mode"}, {"equals", "blur"}};
    vb_props.push_back(std::move(blur_prop));

    vb_props.push_back(json{
        {"key", "image_path"},
        {"path", "virtual_background.image_path"},
        {"type", "file_path"},
        {"label_key", "effect.virtual_bg.image_path"},
        {"default", ""},
        {"filter", "*.png *.jpg *.jpeg *.webp"},
        {"visible_when", json{{"path", "virtual_background.mode"}, {"equals", "image"}}},
    });
    vb_props.push_back(MakeFloatProp(
        "edge_feather", "virtual_background.edge_feather", "effect.virtual_bg.edge_feather",
        0.50f, 0.0f, 1.0f, 0.05f));

    json beauty_props = json::array();
    beauty_props.push_back(json{
        {"key", "enabled"},
        {"path", "beauty.enabled"},
        {"type", "bool"},
        {"label_key", "effect.beauty.enabled"},
        {"default", false},
    });
    beauty_props.push_back(MakeFloatProp(
        "smooth", "beauty.smooth", "effect.beauty.smooth", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "whiten", "beauty.whiten", "effect.beauty.whiten", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "rosiness", "beauty.rosiness", "effect.beauty.rosiness", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "sharpen", "beauty.sharpen", "effect.beauty.sharpen", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "lut_strength", "beauty.lut_strength", "effect.beauty.lut_strength", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(json{
        {"key", "lut_id"},
        {"path", "beauty.lut_id"},
        {"type", "enum"},
        {"label_key", "effect.beauty.lut_id"},
        {"default", ""},
        {"options", json::array({
            json{{"value", ""}, {"label_key", "effect.beauty.lut.none"}},
            json{{"value", "natural"}, {"label_key", "effect.beauty.lut.natural"}},
            json{{"value", "clear"}, {"label_key", "effect.beauty.lut.clear"}},
            json{{"value", "warm"}, {"label_key", "effect.beauty.lut.warm"}},
        })},
    });
    beauty_props.push_back(MakeFloatProp(
        "backlight", "beauty.backlight", "effect.beauty.backlight", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "under_eye", "beauty.under_eye", "effect.beauty.under_eye", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "teeth_whiten", "beauty.teeth_whiten", "effect.beauty.teeth_whiten", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "eye_brighten", "beauty.eye_brighten", "effect.beauty.eye_brighten", 0.0f, 0.0f, 1.0f, 0.05f));
    beauty_props.push_back(MakeFloatProp(
        "nasolabial", "beauty.nasolabial", "effect.beauty.nasolabial", 0.0f, 0.0f, 1.0f, 0.05f));

    json reshape_props = json::array();
    reshape_props.push_back(json{
        {"key", "enabled"},
        {"path", "reshape.enabled"},
        {"type", "bool"},
        {"label_key", "effect.reshape.enabled"},
        {"default", false},
    });
    reshape_props.push_back(json{
        {"key", "max_faces"},
        {"path", "reshape.max_faces"},
        {"type", "int"},
        {"label_key", "effect.reshape.max_faces"},
        {"default", static_cast<int>(kDefaultMaxReshapeFaces)},
        {"min", 1},
        {"max", static_cast<int>(kMaxReshapeFaces)},
        {"step", 1},
    });
    reshape_props.push_back(MakeFloatProp(
        "slim_face", "reshape.slim_face", "effect.reshape.slim_face", 0.0f, 0.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "jaw_slim", "reshape.jaw_slim", "effect.reshape.jaw_slim", 0.0f, 0.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "chin_length", "reshape.chin_length", "effect.reshape.chin_length", 0.0f, -1.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "eye_enlarge", "reshape.eye_enlarge", "effect.reshape.eye_enlarge", 0.0f, 0.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "nose_slim", "reshape.nose_slim", "effect.reshape.nose_slim", 0.0f, 0.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "mouth_width", "reshape.mouth_width", "effect.reshape.mouth_width", 0.0f, -1.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "forehead", "reshape.forehead", "effect.reshape.forehead", 0.0f, -1.0f, 1.0f, 0.05f));
    reshape_props.push_back(MakeFloatProp(
        "brow_lift", "reshape.brow_lift", "effect.reshape.brow_lift", 0.0f, -1.0f, 1.0f, 0.05f));

    json groups = json::array({
        json{
            {"id", "virtual_background"},
            {"label_key", "effect.group.virtual_bg"},
            {"properties", std::move(vb_props)},
        },
        json{
            {"id", "beauty"},
            {"label_key", "effect.group.beauty"},
            {"properties", std::move(beauty_props)},
        },
        json{
            {"id", "reshape"},
            {"label_key", "effect.group.reshape"},
            {"properties", std::move(reshape_props)},
        },
    });

    if (!external_plugin_schema_json.empty() &&
        external_plugin_schema_json.size() <= kMaxPluginParamsJsonBytes) {
        json ext_schema = json::parse(external_plugin_schema_json, nullptr, false);
        if (!ext_schema.is_discarded() && (ext_schema.is_object() || ext_schema.is_array())) {
            json ext_props = json::array();
            if (ext_schema.is_array()) {
                ext_props = std::move(ext_schema);
            } else if (auto p_it = ext_schema.find("properties"); p_it != ext_schema.end() && p_it->is_array()) {
                ext_props = *p_it;
            } else {
                ext_props.push_back(std::move(ext_schema));
            }
            groups.push_back(json{
                {"id", "external_plugin"},
                {"label_key", "effect.group.external_plugin"},
                {"properties", std::move(ext_props)},
            });
        }
    }

    const json schema = {
        {"schema_version", 1},
        {"controller", "cohavora.video_effect.v1"},
        {"groups", std::move(groups)},
    };
    return schema.dump();
}

void VideoEffectController::SetChangeCallback(ChangeCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    change_callback_ = std::move(callback);
}

} // namespace cohavora::plugin
