// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/builtin/builtin_video_effect_assets.h"

#include "src/plugin/pack/model_pack_manager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace cohavora::plugin {
namespace {

constexpr uint32_t kHaldGrid = 64;
constexpr uint32_t kHaldDim = 512; // 8 x 8 tiles of 64 x 64
constexpr uint32_t kPresetBgW = 640;
constexpr uint32_t kPresetBgH = 360;
constexpr uint64_t kMaxPackDownloadBytes = 32ULL * 1024ULL * 1024ULL;

inline float Clamp01(float v) noexcept {
    return std::clamp(v, 0.0f, 1.0f);
}

inline uint8_t FloatToU8(float v) noexcept {
    return static_cast<uint8_t>(std::clamp(std::lround(Clamp01(v) * 255.0f), 0L, 255L));
}

inline float SmoothCurve(float x) noexcept {
    const float c = Clamp01(x);
    return c * c * (3.0f - 2.0f * c);
}

// Evaluates one of the 3 conference portrait color grades in sRGB [0, 1].
void GradePortraitColor(int preset_index, float r, float g, float b, float& out_r, float& out_g, float& out_b) noexcept {
    const float luma = 0.299f * r + 0.587f * g + 0.114f * b;
    // Keep true blacks anchored (no grey fog veil on pupils, hair, or dark garments).
    const float black_guard = SmoothCurve(Clamp01((luma - 0.02f) / 0.16f));

    if (preset_index == 0) {
        // "natural": gentle filmic micro-contrast, balanced skin chroma, highlight roll-off.
        const float sr = r + 0.14f * (SmoothCurve(r) - r);
        const float sg = g + 0.14f * (SmoothCurve(g) - g);
        const float sb = b + 0.12f * (SmoothCurve(b) - b);
        const float shadow_lift = 0.018f * (1.0f - luma) * (1.0f - luma) * black_guard;
        out_r = Clamp01(sr * 1.008f + shadow_lift);
        out_g = Clamp01(sg * 1.003f + shadow_lift);
        out_b = Clamp01(sb * 0.997f + shadow_lift * 0.90f);
        return;
    }

    if (preset_index == 1) {
        // "clear": anchored shadow lift, subtle de-yellowing of tungsten casts, crisp neutral highlights.
        const float shadow_lift = 0.032f * (1.0f - luma) * (1.0f - luma) * black_guard;
        float cr = Clamp01(r + shadow_lift * 0.95f);
        float cg = Clamp01(g + shadow_lift * 1.00f);
        float cb = Clamp01(b + shadow_lift * 1.08f);
        // Reduce yellow cast when R & G exceed B in midtones.
        const float yellowness = std::max(0.0f, std::min(cr, cg) - cb);
        const float mid_w = 4.0f * luma * (1.0f - luma);
        cr = Clamp01(cr - 0.040f * yellowness * mid_w);
        cg = Clamp01(cg - 0.020f * yellowness * mid_w);
        cb = Clamp01(cb + 0.045f * yellowness * mid_w + 0.005f * mid_w);
        // Gentle clarity curve
        out_r = Clamp01(cr + 0.09f * (SmoothCurve(cr) - cr));
        out_g = Clamp01(cg + 0.09f * (SmoothCurve(cg) - cg));
        out_b = Clamp01(cb + 0.09f * (SmoothCurve(cb) - cb));
        return;
    }

    // "warm": restrained golden warmth without yellowing teeth/walls or lifting blacks.
    const float mid_w = 4.0f * luma * (1.0f - luma);
    const float lift = 0.018f * (1.0f - luma) * (1.0f - luma) * black_guard;
    const float wr = Clamp01(r + lift + 0.022f * mid_w);
    const float wg = Clamp01(g + lift + 0.007f * mid_w);
    const float wb = Clamp01(b + lift * 0.70f - 0.015f * mid_w);
    out_r = Clamp01(wr + 0.08f * (SmoothCurve(wr) - wr));
    out_g = Clamp01(wg + 0.08f * (SmoothCurve(wg) - wg));
    out_b = Clamp01(wb + 0.07f * (SmoothCurve(wb) - wb));
}

std::shared_ptr<const std::vector<uint8_t>> BuildHaldClut512(int preset_index) {
    auto pixels = std::make_shared<std::vector<uint8_t>>(size_t{kHaldDim} * kHaldDim * 4u, 255u);
    uint8_t* dst = pixels->data();
    const float inv_max = 1.0f / static_cast<float>(kHaldGrid - 1u);

    for (uint32_t b_idx = 0; b_idx < kHaldGrid; ++b_idx) {
        const uint32_t tile_x = (b_idx % 8u) * kHaldGrid;
        const uint32_t tile_y = (b_idx / 8u) * kHaldGrid;
        const float fb = static_cast<float>(b_idx) * inv_max;
        for (uint32_t g_idx = 0; g_idx < kHaldGrid; ++g_idx) {
            const float fg = static_cast<float>(g_idx) * inv_max;
            const uint32_t y = tile_y + g_idx;
            uint8_t* row = dst + (size_t{y} * kHaldDim + tile_x) * 4u;
            for (uint32_t r_idx = 0; r_idx < kHaldGrid; ++r_idx) {
                const float fr = static_cast<float>(r_idx) * inv_max;
                float out_r = fr;
                float out_g = fg;
                float out_b = fb;
                GradePortraitColor(preset_index, fr, fg, fb, out_r, out_g, out_b);
                row[size_t{r_idx} * 4u + 0u] = FloatToU8(out_r);
                row[size_t{r_idx} * 4u + 1u] = FloatToU8(out_g);
                row[size_t{r_idx} * 4u + 2u] = FloatToU8(out_b);
                row[size_t{r_idx} * 4u + 3u] = 255u;
            }
        }
    }
    return pixels;
}

std::shared_ptr<const std::vector<uint8_t>> BuildPresetBackground(int preset_index) {
    struct Rgb { float r, g, b; };
    Rgb c0{35.0f, 78.0f, 112.0f};
    Rgb c1{76.0f, 134.0f, 181.0f};
    Rgb accent{125.0f, 178.0f, 224.0f};
    if (preset_index == 1) {
        // warm_office
        c0 = {106.0f, 76.0f, 59.0f};
        c1 = {194.0f, 142.0f, 107.0f};
        accent = {232.0f, 196.0f, 156.0f};
    } else if (preset_index == 2) {
        // mint_glass
        c0 = {29.0f, 91.0f, 79.0f};
        c1 = {86.0f, 171.0f, 145.0f};
        accent = {152.0f, 224.0f, 202.0f};
    }

    auto pixels = std::make_shared<std::vector<uint8_t>>(size_t{kPresetBgW} * kPresetBgH * 4u, 255u);
    uint8_t* dst = pixels->data();
    for (uint32_t y = 0; y < kPresetBgH; ++y) {
        const float fy = static_cast<float>(y) / static_cast<float>(kPresetBgH - 1u);
        uint8_t* row = dst + size_t{y} * kPresetBgW * 4u;
        for (uint32_t x = 0; x < kPresetBgW; ++x) {
            const float fx = static_cast<float>(x) / static_cast<float>(kPresetBgW - 1u);
            const float t = Clamp01(0.55f * fx + 0.45f * fy);
            const float dx = fx - 0.72f;
            const float dy = fy - 0.28f;
            const float glow = std::exp(-(dx * dx + dy * dy) * 5.0f) * 0.28f;
            const float r = (c0.r + (c1.r - c0.r) * t) * (1.0f - glow) + accent.r * glow;
            const float g = (c0.g + (c1.g - c0.g) * t) * (1.0f - glow) + accent.g * glow;
            const float b = (c0.b + (c1.b - c0.b) * t) * (1.0f - glow) + accent.b * glow;
            row[size_t{x} * 4u + 0u] = static_cast<uint8_t>(std::clamp(std::lround(r), 0L, 255L));
            row[size_t{x} * 4u + 1u] = static_cast<uint8_t>(std::clamp(std::lround(g), 0L, 255L));
            row[size_t{x} * 4u + 2u] = static_cast<uint8_t>(std::clamp(std::lround(b), 0L, 255L));
            row[size_t{x} * 4u + 3u] = 255u;
        }
    }
    return pixels;
}

struct BuiltinAssetState {
    std::mutex mutex;
    std::array<std::shared_ptr<const std::vector<uint8_t>>, 3> luts{};
    std::array<std::shared_ptr<const std::vector<uint8_t>>, 3> bgs{};
    std::unordered_map<std::string, VisionPackDownloadSpec> download_specs;
    bool default_downloader_registered = false;
};

BuiltinAssetState& AssetState() {
    static auto* const s = new BuiltinAssetState();
    return *s;
}

int LutIdToPresetIndex(std::string_view lut_id) noexcept {
    if (lut_id == kBuiltinLutIdNatural) return 0;
    if (lut_id == kBuiltinLutIdClear) return 1;
    if (lut_id == kBuiltinLutIdWarm) return 2;
    return -1;
}

int PresetUriToBgIndex(std::string_view uri) noexcept {
    if (uri == "preset://studio_blue") return 0;
    if (uri == "preset://warm_office") return 1;
    if (uri == "preset://mint_glass") return 2;
    return -1;
}

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8.data()),
        reinterpret_cast<const char8_t*>(utf8.data() + utf8.size()));
}

#if defined(_WIN32)
bool ParseHttpsUrlWin(const std::string& url,
                      std::wstring& out_host,
                      INTERNET_PORT& out_port,
                      std::wstring& out_path,
                      bool& out_https) {
    if (url.empty() || url.size() > 2048) {
        return false;
    }
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, url.data(), static_cast<int>(url.size()), nullptr, 0);
    if (wlen <= 0) {
        return false;
    }
    std::wstring wurl(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.data(), static_cast<int>(url.size()), wurl.data(), wlen);

    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS && uc.nScheme != INTERNET_SCHEME_HTTP) {
        return false;
    }
    out_https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    out_host.assign(uc.lpszHostName, uc.dwHostNameLength);
    out_port = uc.nPort;
    out_path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo) {
        out_path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    if (out_path.empty()) {
        out_path = L"/";
    }
    return !out_host.empty();
}
#endif

} // namespace

VisionPackAssetPaths GetVisionPackAssetPaths(uint32_t backend_kind) noexcept {
    switch (backend_kind) {
        case 1: // InferenceBackendKind::Ort
            return VisionPackAssetPaths{
                "ort/blazeface_short_range_128.onnx",
                "ort/face_landmarker_v2_256_478.onnx",
                "ort/selfie_segmenter_256x144.onnx",
                "blazeface_short_range_128.onnx",
                "face_landmarker_v2_256_478.onnx",
                "selfie_segmenter_256x144.onnx",
            };
        case 2: // InferenceBackendKind::LiteRt
            return VisionPackAssetPaths{
                "litert/blazeface_short_range_128.tflite",
                "litert/face_landmarker_v2_256_478.tflite",
                "litert/selfie_segmenter_256x144.tflite",
                "blazeface_short_range_128.tflite",
                "face_landmarker_v2_256_478.tflite",
                "selfie_segmenter_256x144.tflite",
            };
        case 3: // InferenceBackendKind::MindSporeLite
            return VisionPackAssetPaths{
                "mslite/blazeface_short_range_128.ms",
                "mslite/face_landmarker_v2_256_478.ms",
                "mslite/selfie_segmenter_256x144.ms",
                "blazeface_short_range_128.ms",
                "face_landmarker_v2_256_478.ms",
                "selfie_segmenter_256x144.ms",
            };
        case 4: // InferenceBackendKind::CoreMl
            return VisionPackAssetPaths{
                "coreml/blazeface_short_range_128.mlmodel",
                "coreml/face_landmarker_v2_256_478.mlmodel",
                "coreml/selfie_segmenter_256x144.mlmodel",
                "blazeface_short_range_128.mlmodel",
                "face_landmarker_v2_256_478.mlmodel",
                "selfie_segmenter_256x144.mlmodel",
            };
        default:
            return VisionPackAssetPaths{};
    }
}

const char* DefaultVisionPackFilenameForCurrentPlatform() noexcept {
#if defined(__ANDROID__)
    return "cohavora.vision.effects.litert.v1.chvpack";
#elif defined(__OHOS__) || defined(COHAVORA_IS_OHOS)
    return "cohavora.vision.effects.mslite.v1.chvpack";
#elif defined(__APPLE__)
    return "cohavora.vision.effects.coreml.v1.chvpack";
#else
    return "cohavora.vision.effects.ort.v1.chvpack";
#endif
}

std::string DefaultVisionPackDownloadUrlForCurrentPlatform() {
#if defined(COHAVORA_VISION_PACK_BASE_URL)
    std::string base(COHAVORA_VISION_PACK_BASE_URL);
#else
    std::string base("https://github.com/a980374208/Cohavora/releases/latest/download/");
#endif
    if (!base.empty() && base.back() != '/') {
        base.push_back('/');
    }
    return base + DefaultVisionPackFilenameForCurrentPlatform();
}

bool GetBuiltinHaldClut512(std::string_view lut_id, BuiltinRgbaImage& out) {
    out = {};
    const int idx = LutIdToPresetIndex(lut_id);
    if (idx < 0 || idx >= 3) {
        return false;
    }
    auto& st = AssetState();
    std::shared_ptr<const std::vector<uint8_t>> ptr;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        ptr = st.luts[static_cast<size_t>(idx)];
    }
    if (!ptr) {
        auto built = BuildHaldClut512(idx);
        std::lock_guard<std::mutex> lock(st.mutex);
        if (!st.luts[static_cast<size_t>(idx)]) {
            st.luts[static_cast<size_t>(idx)] = std::move(built);
        }
        ptr = st.luts[static_cast<size_t>(idx)];
    }
    if (!ptr || ptr->empty()) {
        return false;
    }
    out.rgba = std::move(ptr);
    out.width = kHaldDim;
    out.height = kHaldDim;
    out.stride_bytes = kHaldDim * 4u;
    out.revision = 0x4C555400ULL + static_cast<uint64_t>(idx + 1);
    return true;
}

bool GetBuiltinPresetBackground640x360(std::string_view preset_uri, BuiltinRgbaImage& out) {
    out = {};
    const int idx = PresetUriToBgIndex(preset_uri);
    if (idx < 0 || idx >= 3) {
        return false;
    }
    auto& st = AssetState();
    std::shared_ptr<const std::vector<uint8_t>> ptr;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        ptr = st.bgs[static_cast<size_t>(idx)];
    }
    if (!ptr) {
        auto built = BuildPresetBackground(idx);
        std::lock_guard<std::mutex> lock(st.mutex);
        if (!st.bgs[static_cast<size_t>(idx)]) {
            st.bgs[static_cast<size_t>(idx)] = std::move(built);
        }
        ptr = st.bgs[static_cast<size_t>(idx)];
    }
    if (!ptr || ptr->empty()) {
        return false;
    }
    out.rgba = std::move(ptr);
    out.width = kPresetBgW;
    out.height = kPresetBgH;
    out.stride_bytes = kPresetBgW * 4u;
    out.revision = 0x42475000ULL + static_cast<uint64_t>(idx + 1);
    return true;
}

void ClearBuiltinVideoEffectAssetCache() noexcept {
    auto& st = AssetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    for (auto& p : st.luts) {
        p.reset();
    }
    for (auto& p : st.bgs) {
        p.reset();
    }
}

void ConfigureVisionPackDownload(
    std::string pack_id,
    std::string download_url,
    std::string dest_path) {
    if (pack_id.empty()) {
        pack_id = kBuiltinVisionEffectPackId;
    }
    auto& st = AssetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    VisionPackDownloadSpec spec;
    spec.pack_id = pack_id;
    spec.download_url = std::move(download_url);
    spec.dest_path = std::move(dest_path);
    spec.configured = !spec.dest_path.empty();
    st.download_specs[pack_id] = std::move(spec);
}

VisionPackDownloadSpec GetVisionPackDownloadSpec(std::string_view pack_id) {
    std::string key = pack_id.empty() ? std::string(kBuiltinVisionEffectPackId) : std::string(pack_id);
    auto& st = AssetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.download_specs.find(key);
    if (it != st.download_specs.end()) {
        return it->second;
    }
    return VisionPackDownloadSpec{};
}

void EnsureDefaultPackDownloadCallbackRegistered() {
    auto& st = AssetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (ModelPackManager::Instance().HasPackDownloadCallback()) {
        return;
    }
#if defined(_WIN32)
    ModelPackManager::Instance().SetPackDownloadCallback(
        [](const std::string& url, const std::string& dest, std::string* err) {
            return DownloadPackFileHttpsDefault(url, dest, err);
        });
    st.default_downloader_registered = true;
#endif
}

std::string ConfigureVisionPackEnvironmentForDirectory(const std::string& model_packs_dir) {
    if (model_packs_dir.empty()) {
        return {};
    }
    const char* filename = DefaultVisionPackFilenameForCurrentPlatform();
    if (!filename || filename[0] == '\0') {
        return {};
    }
    std::string dest_path = model_packs_dir;
    const char back = dest_path.back();
    if (back != '/' && back != '\\') {
#if defined(_WIN32)
        dest_path.push_back('\\');
#else
        dest_path.push_back('/');
#endif
    }
    dest_path.append(filename);
    ConfigureVisionPackDownload(
        kBuiltinVisionEffectPackId,
        DefaultVisionPackDownloadUrlForCurrentPlatform(),
        dest_path);
    EnsureDefaultPackDownloadCallbackRegistered();
    return dest_path;
}

bool DownloadPackFileHttpsDefault(
    const std::string& download_url,
    const std::string& dest_path,
    std::string* out_error) {
    if (download_url.empty() || dest_path.empty()) {
        if (out_error) *out_error = "invalid_download_args";
        return false;
    }
    if (download_url.rfind("https://", 0) != 0) {
        if (out_error) *out_error = "https_required_for_model_pack";
        return false;
    }

#if defined(_WIN32)
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring path;
    bool is_https = true;
    if (!ParseHttpsUrlWin(download_url, host, port, path, is_https)) {
        if (out_error) *out_error = "invalid_download_url";
        return false;
    }
    if (!is_https) {
        if (out_error) *out_error = "https_required_for_model_pack";
        return false;
    }

    HINTERNET h_session = WinHttpOpen(
        L"CohavoraModelPack/1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!h_session) {
        if (out_error) *out_error = "winhttp_open_failed";
        return false;
    }
    WinHttpSetTimeouts(h_session, 10000, 10000, 15000, 20000);

    HINTERNET h_connect = WinHttpConnect(h_session, host.c_str(), port, 0);
    if (!h_connect) {
        WinHttpCloseHandle(h_session);
        if (out_error) *out_error = "winhttp_connect_failed";
        return false;
    }

    HINTERNET h_req = WinHttpOpenRequest(
        h_connect,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);
    if (!h_req) {
        WinHttpCloseHandle(h_connect);
        WinHttpCloseHandle(h_session);
        if (out_error) *out_error = "winhttp_request_failed";
        return false;
    }

    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(h_req, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    bool ok = false;
    std::error_code ec;
    const auto dst_p = Utf8ToPath(dest_path);
    const auto tmp_p = Utf8ToPath(dest_path + ".downloading");
    if (dst_p.has_parent_path()) {
        std::filesystem::create_directories(dst_p.parent_path(), ec);
    }

    if (WinHttpSendRequest(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(h_req, nullptr)) {
        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        WinHttpQueryHeaders(
            h_req,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &status_size,
            WINHTTP_NO_HEADER_INDEX);
        if (status_code == 200) {
            std::ofstream ofs(tmp_p, std::ios::binary | std::ios::trunc);
            if (ofs.is_open()) {
                uint64_t total_written = 0;
                std::array<char, 32768> buf{};
                bool stream_ok = true;
                for (;;) {
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(h_req, &avail)) {
                        stream_ok = false;
                        break;
                    }
                    if (avail == 0) {
                        break;
                    }
                    DWORD to_read = static_cast<DWORD>(std::min<DWORD>(avail, static_cast<DWORD>(buf.size())));
                    DWORD bytes_read = 0;
                    if (!WinHttpReadData(h_req, buf.data(), to_read, &bytes_read)) {
                        stream_ok = false;
                        break;
                    }
                    if (bytes_read == 0) {
                        break;
                    }
                    total_written += bytes_read;
                    if (total_written > kMaxPackDownloadBytes) {
                        stream_ok = false;
                        if (out_error) *out_error = "pack_download_exceeds_limit";
                        break;
                    }
                    ofs.write(buf.data(), static_cast<std::streamsize>(bytes_read));
                    if (!ofs.good()) {
                        stream_ok = false;
                        if (out_error) *out_error = "pack_disk_write_failed";
                        break;
                    }
                }
                ofs.close();
                if (stream_ok && total_written > 0) {
                    std::filesystem::rename(tmp_p, dst_p, ec);
                    if (!ec) {
                        ok = true;
                    } else if (out_error) {
                        *out_error = "pack_atomic_rename_failed";
                    }
                }
            } else if (out_error) {
                *out_error = "pack_temp_open_failed";
            }
        } else if (out_error) {
            *out_error = "pack_http_status_" + std::to_string(status_code);
        }
    } else if (out_error) {
        *out_error = "winhttp_send_or_recv_failed";
    }

    if (!ok) {
        std::filesystem::remove(tmp_p, ec);
    }
    WinHttpCloseHandle(h_req);
    WinHttpCloseHandle(h_connect);
    WinHttpCloseHandle(h_session);
    return ok;
#else
    if (out_error) {
        *out_error = "platform_downloader_callback_required";
    }
    return false;
#endif
}

} // namespace cohavora::plugin
