// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/dx11_effect_renderer.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include "dx11_effect_shaders_bc.h"
#include "src/platform/win/shared_d3d11_device_manager.h"
#include "src/plugin/video/video_effect_pipeline.h"

namespace cohavora::plugin {

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t kAsyncInferWidth = 640u;
constexpr uint32_t kAsyncInferHeight = 360u;

struct alignas(16) Pass1CBuffer {
    float yuv_row0[4]{};
    float yuv_row1[4]{};
    float yuv_row2[4]{};
    float yuv_offset[4]{};
    float beauty_params[4]{}; // smooth, whiten, rosiness, sharpen
    float lut_params[4]{};    // lut_strength, lut_grid_size, has_lut, input_format
    float frame_size[4]{};    // w, h, 1/w, 1/h
    uint32_t meta_counts[4]{}; // active_faces, beauty_enabled, 0, 0
    float adv_params[4]{};    // backlight, under_eye_scale, teeth_whiten, eye_brighten
    float adapt_params[4]{};  // confidence_fade, backlight_lift, estimated_noise, has_semantic_mask
    float extra_flags[4]{};   // has_skin_lowfreq, face_area_scale, 0, 0
    float ellipses[12][4]{};
    float ellipse_trig[12][4]{};
};
static_assert(sizeof(Pass1CBuffer) == 560 && (sizeof(Pass1CBuffer) % 16) == 0,
              "Pass1CBuffer must match HLSL Pass1Params 16-byte layout");

struct alignas(16) Pass2CBuffer {
    float eye_warps[4][4]{};
    float frame_info[4]{}; // aspect_hw, has_mask, 0, 0
};

struct alignas(16) KawaseCBuffer {
    float k_params[4]{}; // 1/dst_w, 1/dst_h, offset_scale, has_prev_mask
};

struct alignas(16) Pass3CBuffer {
    float bg_params[4]{};   // mode, blur_strength, edge_feather, has_mask
    float tex_info[4]{};    // frame_w, frame_h, mask_w, mask_h
    float bg_uv_xform[4]{}; // scale_x, scale_y, offset_x, offset_y
    float flags[4]{};       // has_bg_image, has_pre_guided_mask, privacy_shield, blur_premul_bg
};

struct alignas(16) Nv12CBuffer {
    float nv12_params[4]{}; // 1/w, 1/h, matrix, full_range
};

struct alignas(16) GuidedCsCBuffer {
    uint32_t dims[4]{}; // width, height, 0, 0
    float params[4]{};  // 1/width, 1/height, edge_feather, inv_sigma_luma2
};

struct ComputeTarget2D {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11ShaderResourceView> srv;
    uint32_t width = 0;
    uint32_t height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;

    void Reset() noexcept {
        srv.Reset();
        uav.Reset();
        texture.Reset();
        width = 0;
        height = 0;
        format = DXGI_FORMAT_UNKNOWN;
    }
};

struct RenderTarget2D {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    uint32_t width = 0;
    uint32_t height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;

    void Reset() noexcept {
        srv.Reset();
        rtv.Reset();
        texture.Reset();
        width = 0;
        height = 0;
        format = DXGI_FORMAT_UNKNOWN;
    }
};

struct DynamicTexture2D {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t revision = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;

    void Reset() noexcept {
        srv.Reset();
        texture.Reset();
        width = 0;
        height = 0;
        revision = 0;
        format = DXGI_FORMAT_UNKNOWN;
    }
};

struct ImportedInputSlot {
    uint64_t allocation_id = 0;
    uintptr_t raw_handle = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv_y;
    ComPtr<ID3D11ShaderResourceView> srv_uv;
    uintptr_t raw_fence_handle = 0;
    ComPtr<ID3D11Fence> ready_fence;

    void Reset() noexcept {
        ready_fence.Reset();
        srv_uv.Reset();
        srv_y.Reset();
        texture.Reset();
        allocation_id = 0;
        raw_handle = 0;
        raw_fence_handle = 0;
        width = 0;
        height = 0;
    }
};

struct ReaderFenceRecord {
    ComPtr<ID3D11Fence> fence;
    uint64_t value = 0;
};

struct SlotLeaseState {
    std::mutex mutex;
    bool in_use = false;
    bool discard_texture = false;
    std::array<ReaderFenceRecord, 4> readers{};
};

struct SlotReleaseProxy {
    std::shared_ptr<SlotLeaseState> state;
    // Own shared DX11 output texture + fence + NT handle so pool teardown/rebuild
    // never invalidates an in-flight descriptor before its consumer releases it.
    ComPtr<ID3D11Texture2D> texture_nv12;
    ComPtr<ID3D11Fence> ready_fence;
    HANDLE ready_fence_handle = nullptr; // NT handle owned here; closed when refcount hits 0
    std::atomic<uint32_t> refcount{1};

    ~SlotReleaseProxy() noexcept {
        if (ready_fence_handle) {
            CloseHandle(ready_fence_handle);
            ready_fence_handle = nullptr;
        }
        ready_fence.Reset();
        texture_nv12.Reset();
    }
};

void ReleasePooledFrameCallback(void* owner, const lk_native_sync_token* retirement_sync) {
    auto* proxy = static_cast<SlotReleaseProxy*>(owner);
    if (!proxy) {
        return;
    }
    if (proxy->state) {
        std::lock_guard<std::mutex> lock(proxy->state->mutex);
        proxy->state->in_use = false;
        if (!retirement_sync ||
            retirement_sync->struct_size != sizeof(lk_native_sync_token) ||
            retirement_sync->sync_kind != LK_NATIVE_SYNC_DX11_FENCE ||
            retirement_sync->handle == 0 ||
            retirement_sync->value == 0) {
            // Contract invariant #3: if consumer does not supply a valid retirement fence,
            // retire this allocation rather than risking in-place overwrite.
            proxy->state->discard_texture = true;
        } else {
            auto* fence = reinterpret_cast<ID3D11Fence*>(retirement_sync->handle);
            bool recorded = false;
            for (auto& r : proxy->state->readers) {
                if (r.fence.Get() == fence) {
                    r.value = (std::max)(r.value, retirement_sync->value);
                    recorded = true;
                    break;
                }
            }
            if (!recorded) {
                for (auto& r : proxy->state->readers) {
                    if (!r.fence || r.fence->GetCompletedValue() >= r.value) {
                        r.fence = fence;
                        r.value = retirement_sync->value;
                        recorded = true;
                        break;
                    }
                }
            }
            if (!recorded) {
                proxy->state->discard_texture = true;
            }
        }
    }
    if (proxy->refcount.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        delete proxy;
    }
}

struct OutputPoolSlot {
    ComPtr<ID3D11Texture2D> texture_nv12;
    HANDLE shared_handle = nullptr; // KMT handle owned by texture_nv12 (do not CloseHandle)
    ComPtr<ID3D11RenderTargetView> rtv_y;
    ComPtr<ID3D11RenderTargetView> rtv_uv;
    ComPtr<ID3D11Fence> ready_fence;
    HANDLE ready_fence_handle = nullptr; // NT handle, must CloseHandle
    uint64_t ready_sequence = 0;
    uint64_t allocation_id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    std::shared_ptr<SlotLeaseState> lease_state;
    SlotReleaseProxy* release_proxy = nullptr;

    void Reset() noexcept {
        if (!release_proxy && ready_fence_handle) {
            CloseHandle(ready_fence_handle);
        }
        ready_fence_handle = nullptr;
        ready_fence.Reset();
        rtv_uv.Reset();
        rtv_y.Reset();
        texture_nv12.Reset();
        shared_handle = nullptr;
        ready_sequence = 0;
        allocation_id = 0;
        width = 0;
        height = 0;
        if (release_proxy) {
            if (release_proxy->refcount.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
                delete release_proxy;
            }
            release_proxy = nullptr;
        }
        lease_state.reset();
    }
};

std::atomic<uint64_t> g_next_allocation_id{1};

bool IsDeviceLostHr(HRESULT hr, ID3D11Device* device) noexcept {
    if (hr == DXGI_ERROR_DEVICE_REMOVED ||
        hr == DXGI_ERROR_DEVICE_RESET ||
        hr == DXGI_ERROR_DEVICE_HUNG ||
        hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR) {
        return true;
    }
    if (FAILED(hr) && device) {
        const HRESULT reason = device->GetDeviceRemovedReason();
        if (reason != S_OK) {
            return true;
        }
    }
    return false;
}

void FillYuvMatrix(uint32_t color_matrix, uint32_t color_range, Pass1CBuffer& cb) noexcept {
    const uint32_t matrix = (color_matrix == 0) ? 1u : color_matrix; // Unspecified -> BT.601
    const bool full_range = (color_range == 2u);

    std::memset(cb.yuv_row0, 0, sizeof(cb.yuv_row0));
    std::memset(cb.yuv_row1, 0, sizeof(cb.yuv_row1));
    std::memset(cb.yuv_row2, 0, sizeof(cb.yuv_row2));
    cb.yuv_offset[0] = full_range ? 0.0f : -16.0f / 255.0f;
    cb.yuv_offset[1] = -0.5f;
    cb.yuv_offset[2] = -0.5f;
    cb.yuv_offset[3] = 0.0f;

    switch (matrix) {
        case 2: // BT.709
            cb.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row0[2] = full_range ? 1.574800f : 1.792741f;
            cb.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row1[1] = full_range ? -0.187324f : -0.213249f;
            cb.yuv_row1[2] = full_range ? -0.468124f : -0.532909f;
            cb.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row2[1] = full_range ? 1.855600f : 2.112402f;
            break;
        case 3: // BT.2020 NCL
            cb.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row0[2] = full_range ? 1.474600f : 1.678674f;
            cb.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row1[1] = full_range ? -0.164553f : -0.187326f;
            cb.yuv_row1[2] = full_range ? -0.571353f : -0.650424f;
            cb.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row2[1] = full_range ? 1.881400f : 2.141772f;
            break;
        case 1: // BT.601
        default:
            cb.yuv_row0[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row0[2] = full_range ? 1.402000f : 1.596027f;
            cb.yuv_row1[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row1[1] = full_range ? -0.344136f : -0.391762f;
            cb.yuv_row1[2] = full_range ? -0.714136f : -0.812968f;
            cb.yuv_row2[0] = full_range ? 1.0f : 1.164383f;
            cb.yuv_row2[1] = full_range ? 1.772000f : 2.017232f;
            break;
    }
}

void WriteEllipse(
    const FeatureProtectionEllipse& ell,
    float* out_xyzw,
    float* out_trig) noexcept {
    out_xyzw[0] = ell.center_x;
    out_xyzw[1] = ell.center_y;
    out_xyzw[2] = ell.radius_x;
    out_xyzw[3] = ell.radius_y;
    if (ell.radius_x > 1e-5f && ell.radius_y > 1e-5f) {
        out_trig[0] = std::cos(ell.angle_rad);
        out_trig[1] = std::sin(ell.angle_rad);
        out_trig[2] = 1.0f / ell.radius_x;
        out_trig[3] = 1.0f / ell.radius_y;
    } else {
        out_trig[0] = 1.0f;
        out_trig[1] = 0.0f;
        out_trig[2] = 0.0f;
        out_trig[3] = 0.0f;
    }
}

uint32_t InferLutGridSize(const EffectImageInput& lut) noexcept {
    if (lut.lut_grid_size >= 16u) {
        return lut.lut_grid_size;
    }
    if (lut.width == 512u && lut.height == 512u) {
        return 64u;
    }
    if (lut.height >= 16u && lut.width == lut.height * lut.height) {
        return lut.height;
    }
    return 64u;
}

float ComputeFaceAreaScale(const FaceReshapeMeshOutput* mesh) noexcept {
    if (!mesh || mesh->active_face_count == 0u) {
        return 1.0f;
    }
    const uint32_t n = (std::min)(mesh->active_face_count, kMaxReshapeFaces);
    float max_area = 0.0f;
    for (uint32_t f = 0; f < n; ++f) {
        max_area = (std::max)(max_area, mesh->faces[f].bounding_area);
    }
    if (max_area <= 1e-5f) {
        return 1.0f;
    }
    const float t = std::clamp((max_area - 0.003f) / (0.022f - 0.003f), 0.0f, 1.0f);
    const float smooth_t = t * t * (3.0f - 2.0f * t);
    return 0.55f + 0.45f * smooth_t;
}

} // namespace

struct Dx11EffectRenderer::Impl {
    mutable std::mutex mutex;

    bool initialized = false;
    bool adopted_external_device = false;
    bool gpu_nv12_rtv_supported = false;
    uint32_t requested_luid_low = 0;
    int32_t requested_luid_high = 0;
    LUID adapter_luid{};
    D3D_FEATURE_LEVEL feature_level = D3D_FEATURE_LEVEL_11_0;

    std::shared_ptr<livekit::win::SharedD3d11DeviceEntry> shared_dev_entry;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11Device1> device1;
    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11DeviceContext4> context4;

    // Precompiled /O3 shaders & pipeline states
    ComPtr<ID3D11VertexShader> vs_fullscreen;
    ComPtr<ID3D11VertexShader> vs_mesh_warp;
    ComPtr<ID3D11InputLayout> mesh_input_layout;

    ComPtr<ID3D11PixelShader> ps_decode_rgb;
    ComPtr<ID3D11PixelShader> ps_prepass_skin_down;
    ComPtr<ID3D11PixelShader> ps_prepass_skin_guided;
    ComPtr<ID3D11PixelShader> ps_pass1_beauty;
    ComPtr<ID3D11PixelShader> ps_pass2_reshape;
    ComPtr<ID3D11PixelShader> ps_mask_ema;
    ComPtr<ID3D11PixelShader> ps_kawase_down;
    ComPtr<ID3D11PixelShader> ps_kawase_down_bg_premul;
    ComPtr<ID3D11PixelShader> ps_kawase_up;
    ComPtr<ID3D11PixelShader> ps_pass3_composite;
    ComPtr<ID3D11PixelShader> ps_nv12_y;
    ComPtr<ID3D11PixelShader> ps_nv12_uv;
    ComPtr<ID3D11ComputeShader> cs_guided_horiz;
    ComPtr<ID3D11ComputeShader> cs_guided_vert;

    ComPtr<ID3D11SamplerState> linear_clamp;
    ComPtr<ID3D11SamplerState> point_clamp;
    ComPtr<ID3D11RasterizerState> rs_no_cull;
    ComPtr<ID3D11DepthStencilState> ds_disabled;
    ComPtr<ID3D11BlendState> bs_opaque;

    ComPtr<ID3D11Buffer> cb_pass1;
    ComPtr<ID3D11Buffer> cb_pass2;
    ComPtr<ID3D11Buffer> cb_kawase;
    ComPtr<ID3D11Buffer> cb_pass3;
    ComPtr<ID3D11Buffer> cb_nv12;
    ComPtr<ID3D11Buffer> cb_guided_cs;

    ComPtr<ID3D11Buffer> mesh_vb;
    ComPtr<ID3D11Buffer> mesh_ib;

    // Intermediate GPU render targets (allocated on demand at frame resolution)
    RenderTarget2D rt_pass0_rgb;
    RenderTarget2D rt_skin_down_half;
    RenderTarget2D rt_skin_lowfreq;
    RenderTarget2D rt_pass1;
    RenderTarget2D rt_pass2_color;
    RenderTarget2D rt_pass2_mask;
    RenderTarget2D rt_pass2_alt_color;
    RenderTarget2D rt_pass2_alt_mask;
    RenderTarget2D rt_pass3_rgba;
    ComputeTarget2D cs_guided_tmp;
    ComputeTarget2D cs_guided_mask;

    // Dual-slot 640x360 zero-wait async inference downsample ring (allocated lazily on request)
    RenderTarget2D rt_infer_640x360;
    std::array<ComPtr<ID3D11Texture2D>, 2> staging_infer{};
    std::array<bool, 2> staging_infer_pending{false, false};
    std::array<int64_t, 2> staging_infer_ts{0, 0};
    std::array<uint32_t, 2> staging_infer_rot{0, 0};
    std::array<uint32_t, 2> staging_infer_w{0, 0};
    std::array<uint32_t, 2> staging_infer_h{0, 0};
    uint32_t infer_write_slot = 0;

    // Dual-Kawase 3-level pyramid (W/2, W/4, W/8, plus upsample W/4 & W/2)
    RenderTarget2D rt_kawase_down1;
    RenderTarget2D rt_kawase_down2;
    RenderTarget2D rt_kawase_down3;
    RenderTarget2D rt_kawase_up2;
    RenderTarget2D rt_kawase_up1;

    // Mask textures & temporal EMA ping-pong
    DynamicTexture2D tex_seg_raw;
    DynamicTexture2D tex_semantic_mask;
    std::array<RenderTarget2D, 2> rt_mask_ema{};
    uint32_t mask_ema_index = 0;
    bool mask_ema_valid = false;

    // Static/infrequent asset textures (uploaded only when revision changes)
    DynamicTexture2D tex_bg_image;
    DynamicTexture2D tex_lut;

    // Reusable CPU upload textures (for ProcessCpuToNative / ProcessCpuToCpuFallback)
    std::array<DynamicTexture2D, 3> cpu_upload_planes{};
    uint32_t cpu_upload_format = 0;
    uint32_t cpu_upload_w = 0;
    uint32_t cpu_upload_h = 0;

    // Bounded 4-slot import cache & bounded 4-slot DX11_SHARED_NV12 output pool
    std::array<ImportedInputSlot, kMaxPoolSlots> import_slots{};
    size_t next_import_evict = 0;
    std::array<OutputPoolSlot, kMaxPoolSlots> output_pool{};

    // Input retirement fence (for external native inputs)
    ComPtr<ID3D11Fence> input_retire_fence;
    uint64_t input_retire_seq = 0;

    // Lazily allocated ONLY inside ProcessCpuToCpuFallback() (NEVER at Initialize or native path!)
    ComPtr<ID3D11Texture2D> staging_readback_tex;
    uint32_t staging_readback_w = 0;
    uint32_t staging_readback_h = 0;
    DXGI_FORMAT staging_readback_fmt = DXGI_FORMAT_UNKNOWN;
    std::vector<uint8_t> fallback_cpu_buf;

    // Diagnostics
    EffectRenderDiagnostics diag{};

    ~Impl() {
        ShutdownLocked();
    }

    std::unique_lock<std::mutex> LockSharedContextIfNeeded() const {
        if (shared_dev_entry && shared_dev_entry->context_mutex) {
            return std::unique_lock<std::mutex>(*shared_dev_entry->context_mutex);
        }
        return {};
    }

    bool CreateDeviceInternal(
        uint32_t luid_low,
        int32_t luid_high,
        ID3D11Device* external_device,
        std::string* out_error) {
        if (external_device) {
            device = external_device;
            device->GetImmediateContext(&context);
            adopted_external_device = true;
            shared_dev_entry.reset();
        } else {
            adopted_external_device = false;
            auto& mgr = livekit::win::SharedD3d11DeviceManager::Instance();
            if (luid_low != 0 || luid_high != 0) {
                LUID req_luid{};
                req_luid.LowPart = luid_low;
                req_luid.HighPart = luid_high;
                shared_dev_entry = mgr.AcquireForAdapter(req_luid);
            }
            if (!shared_dev_entry) {
                shared_dev_entry = mgr.AcquireDefaultDevice();
            }
            if (shared_dev_entry && shared_dev_entry->device && shared_dev_entry->context) {
                device = shared_dev_entry->device;
                context = shared_dev_entry->context;
            } else {
                shared_dev_entry.reset();
                constexpr D3D_FEATURE_LEVEL kLevels[] = {
                    D3D_FEATURE_LEVEL_11_1,
                    D3D_FEATURE_LEVEL_11_0,
                    D3D_FEATURE_LEVEL_10_1,
                };
                D3D_FEATURE_LEVEL actual_level = D3D_FEATURE_LEVEL_11_0;
                // Headless/VM rescue to WARP only if hardware device creation fails.
                const HRESULT hr = D3D11CreateDevice(
                    nullptr,
                    D3D_DRIVER_TYPE_WARP,
                    nullptr,
                    D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                    kLevels,
                    static_cast<UINT>(std::size(kLevels)),
                    D3D11_SDK_VERSION,
                    &device,
                    &actual_level,
                    &context);
                if (FAILED(hr) || !device || !context) {
                    diag.last_error_code = static_cast<uint32_t>(hr);
                    if (out_error) {
                        *out_error = "D3D11CreateDevice failed";
                    }
                    return false;
                }
            }
        }

        feature_level = device->GetFeatureLevel();
        device.As(&device1);
        device.As(&device5);
        context.As(&context4);

        ComPtr<IDXGIDevice> dxgi_dev;
        ComPtr<IDXGIAdapter> dxgi_adapter;
        DXGI_ADAPTER_DESC ad_desc{};
        if (SUCCEEDED(device.As(&dxgi_dev)) &&
            SUCCEEDED(dxgi_dev->GetAdapter(&dxgi_adapter)) &&
            SUCCEEDED(dxgi_adapter->GetDesc(&ad_desc))) {
            adapter_luid = ad_desc.AdapterLuid;
        }

        // Probe NV12 render target view capability (supported on WDDM 1.2+ / Win8+).
        UINT fmt_support = 0;
        gpu_nv12_rtv_supported =
            SUCCEEDED(device->CheckFormatSupport(DXGI_FORMAT_NV12, &fmt_support)) &&
            ((fmt_support & D3D11_FORMAT_SUPPORT_RENDER_TARGET) != 0);
        diag.gpu_nv12_rtv_supported = gpu_nv12_rtv_supported;

        if (!CreateShadersAndResources(out_error)) {
            ShutdownLocked();
            return false;
        }

        if (device5) {
            device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&input_retire_fence));
        }

        initialized = true;
        diag.initialized = true;
        return true;
    }

    bool CreateShadersAndResources(std::string* out_error) {
        auto check_hr = [&](HRESULT hr, const char* what) -> bool {
            if (FAILED(hr)) {
                diag.last_error_code = static_cast<uint32_t>(hr);
                if (out_error) {
                    *out_error = what;
                }
                return false;
            }
            return true;
        };

        if (!check_hr(device->CreateVertexShader(
                kDx11Bc_VS_Fullscreen, sizeof(kDx11Bc_VS_Fullscreen), nullptr, &vs_fullscreen),
                "CreateVertexShader(VS_Fullscreen)") ||
            !check_hr(device->CreateVertexShader(
                kDx11Bc_VS_MeshWarp, sizeof(kDx11Bc_VS_MeshWarp), nullptr, &vs_mesh_warp),
                "CreateVertexShader(VS_MeshWarp)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_DecodeInputRgb, sizeof(kDx11Bc_PS_DecodeInputRgb), nullptr, &ps_decode_rgb),
                "CreatePixelShader(PS_DecodeInputRgb)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_PrePass_SkinDown, sizeof(kDx11Bc_PS_PrePass_SkinDown), nullptr, &ps_prepass_skin_down),
                "CreatePixelShader(PS_PrePass_SkinDown)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_PrePass_SkinGuided, sizeof(kDx11Bc_PS_PrePass_SkinGuided), nullptr, &ps_prepass_skin_guided),
                "CreatePixelShader(PS_PrePass_SkinGuided)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_Pass1_Beauty, sizeof(kDx11Bc_PS_Pass1_Beauty), nullptr, &ps_pass1_beauty),
                "CreatePixelShader(PS_Pass1_Beauty)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_Pass2_ReshapeWarp, sizeof(kDx11Bc_PS_Pass2_ReshapeWarp), nullptr, &ps_pass2_reshape),
                "CreatePixelShader(PS_Pass2_ReshapeWarp)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_MaskTemporalEma, sizeof(kDx11Bc_PS_MaskTemporalEma), nullptr, &ps_mask_ema),
                "CreatePixelShader(PS_MaskTemporalEma)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_KawaseDown, sizeof(kDx11Bc_PS_KawaseDown), nullptr, &ps_kawase_down),
                "CreatePixelShader(PS_KawaseDown)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_KawaseDownBgPremul, sizeof(kDx11Bc_PS_KawaseDownBgPremul), nullptr, &ps_kawase_down_bg_premul),
                "CreatePixelShader(PS_KawaseDownBgPremul)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_KawaseUp, sizeof(kDx11Bc_PS_KawaseUp), nullptr, &ps_kawase_up),
                "CreatePixelShader(PS_KawaseUp)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_Pass3_Composite, sizeof(kDx11Bc_PS_Pass3_Composite), nullptr, &ps_pass3_composite),
                "CreatePixelShader(PS_Pass3_Composite)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_RgbaToNv12_Y, sizeof(kDx11Bc_PS_RgbaToNv12_Y), nullptr, &ps_nv12_y),
                "CreatePixelShader(PS_RgbaToNv12_Y)") ||
            !check_hr(device->CreatePixelShader(
                kDx11Bc_PS_RgbaToNv12_UV, sizeof(kDx11Bc_PS_RgbaToNv12_UV), nullptr, &ps_nv12_uv),
                "CreatePixelShader(PS_RgbaToNv12_UV)")) {
            return false;
        }
        diag.using_precompiled_shaders = true;

        if (feature_level >= D3D_FEATURE_LEVEL_11_0) {
            if (FAILED(device->CreateComputeShader(
                    kDx11Bc_CS_GuidedMaskHoriz,
                    sizeof(kDx11Bc_CS_GuidedMaskHoriz),
                    nullptr,
                    &cs_guided_horiz)) ||
                FAILED(device->CreateComputeShader(
                    kDx11Bc_CS_GuidedMaskVert,
                    sizeof(kDx11Bc_CS_GuidedMaskVert),
                    nullptr,
                    &cs_guided_vert))) {
                cs_guided_horiz.Reset();
                cs_guided_vert.Reset();
            }
        }

        const D3D11_INPUT_ELEMENT_DESC mesh_layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        };
        if (!check_hr(device->CreateInputLayout(
                mesh_layout,
                static_cast<UINT>(std::size(mesh_layout)),
                kDx11Bc_VS_MeshWarp,
                sizeof(kDx11Bc_VS_MeshWarp),
                &mesh_input_layout),
                "CreateInputLayout(mesh)")) {
            return false;
        }

        // Samplers
        D3D11_SAMPLER_DESC samp{};
        samp.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        samp.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        samp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samp.MaxLOD = D3D11_FLOAT32_MAX;
        samp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        if (!check_hr(device->CreateSamplerState(&samp, &linear_clamp), "CreateSamplerState(linear)")) {
            return false;
        }
        samp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        if (!check_hr(device->CreateSamplerState(&samp, &point_clamp), "CreateSamplerState(point)")) {
            return false;
        }

        // Rasterizer (no culling so 264 triangles never drop due to winding)
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = FALSE;
        if (!check_hr(device->CreateRasterizerState(&rs, &rs_no_cull), "CreateRasterizerState")) {
            return false;
        }

        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable = FALSE;
        ds.StencilEnable = FALSE;
        if (!check_hr(device->CreateDepthStencilState(&ds, &ds_disabled), "CreateDepthStencilState")) {
            return false;
        }

        D3D11_BLEND_DESC bs{};
        bs.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        bs.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (!check_hr(device->CreateBlendState(&bs, &bs_opaque), "CreateBlendState")) {
            return false;
        }

        auto make_cb = [&](UINT bytes, ComPtr<ID3D11Buffer>& out_buf) -> bool {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = (bytes + 15u) & ~15u;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            return check_hr(device->CreateBuffer(&desc, nullptr, &out_buf), "CreateBuffer(CB)");
        };
        if (!make_cb(sizeof(Pass1CBuffer), cb_pass1) ||
            !make_cb(sizeof(Pass2CBuffer), cb_pass2) ||
            !make_cb(sizeof(KawaseCBuffer), cb_kawase) ||
            !make_cb(sizeof(Pass3CBuffer), cb_pass3) ||
            !make_cb(sizeof(Nv12CBuffer), cb_nv12) ||
            !make_cb(sizeof(GuidedCsCBuffer), cb_guided_cs)) {
            return false;
        }

        // Dynamic vertex buffer for 145 ReshapeMeshVertex entries
        {
            D3D11_BUFFER_DESC vbd{};
            vbd.ByteWidth = kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex);
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (!check_hr(device->CreateBuffer(&vbd, nullptr, &mesh_vb), "CreateBuffer(mesh_vb)")) {
                return false;
            }
        }

        // Static index buffer for 264 triangles (792 uint16_t indices)
        {
            const auto& indices = FaceReshapeMeshSolver::TriangleIndices();
            D3D11_BUFFER_DESC ibd{};
            ibd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint16_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init_data{};
            init_data.pSysMem = indices.data();
            if (!check_hr(device->CreateBuffer(&ibd, &init_data, &mesh_ib), "CreateBuffer(mesh_ib)")) {
                return false;
            }
        }

        return true;
    }

    void ReleaseAsyncInferResourcesLocked() noexcept {
        rt_infer_640x360.Reset();
        for (auto& st : staging_infer) {
            st.Reset();
        }
        staging_infer_pending = {false, false};
        staging_infer_ts = {0, 0};
        staging_infer_rot = {0, 0};
        staging_infer_w = {0, 0};
        staging_infer_h = {0, 0};
        infer_write_slot = 0;
    }

    bool EnsureInferStagingSlot(uint32_t slot, uint32_t inf_w, uint32_t inf_h, HRESULT& out_hr) {
        const uint32_t idx = slot & 1u;
        if (staging_infer[idx] && staging_infer_w[idx] == inf_w && staging_infer_h[idx] == inf_h) {
            out_hr = S_OK;
            return true;
        }
        staging_infer[idx].Reset();
        staging_infer_pending[idx] = false;
        staging_infer_w[idx] = 0u;
        staging_infer_h[idx] = 0u;
        D3D11_TEXTURE2D_DESC sd{};
        sd.Width = inf_w;
        sd.Height = inf_h;
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        out_hr = device->CreateTexture2D(&sd, nullptr, &staging_infer[idx]);
        if (SUCCEEDED(out_hr) && staging_infer[idx]) {
            staging_infer_w[idx] = inf_w;
            staging_infer_h[idx] = inf_h;
            return true;
        }
        return false;
    }

    void ReleaseIntermediateEffectTargetsLocked() noexcept {
        rt_pass0_rgb.Reset();
        rt_skin_down_half.Reset();
        rt_skin_lowfreq.Reset();
        rt_pass2_color.Reset();
        rt_pass2_mask.Reset();
        rt_pass2_alt_color.Reset();
        rt_pass2_alt_mask.Reset();
        rt_pass3_rgba.Reset();
        cs_guided_tmp.Reset();
        cs_guided_mask.Reset();
        rt_kawase_down1.Reset();
        rt_kawase_down2.Reset();
        rt_kawase_down3.Reset();
        rt_kawase_up2.Reset();
        rt_kawase_up1.Reset();
        tex_seg_raw.Reset();
        tex_semantic_mask.Reset();
        for (auto& rt : rt_mask_ema) {
            rt.Reset();
        }
        mask_ema_index = 0;
        mask_ema_valid = false;
        tex_bg_image.Reset();
        tex_lut.Reset();
        diag.using_compute_guided_filter = false;
    }

    void ReleaseGpuWorkingResources() noexcept {
        rt_pass0_rgb.Reset();
        rt_skin_down_half.Reset();
        rt_skin_lowfreq.Reset();
        rt_pass1.Reset();
        rt_pass2_color.Reset();
        rt_pass2_mask.Reset();
        rt_pass2_alt_color.Reset();
        rt_pass2_alt_mask.Reset();
        rt_pass3_rgba.Reset();
        cs_guided_tmp.Reset();
        cs_guided_mask.Reset();
        ReleaseAsyncInferResourcesLocked();
        rt_kawase_down1.Reset();
        rt_kawase_down2.Reset();
        rt_kawase_down3.Reset();
        rt_kawase_up2.Reset();
        rt_kawase_up1.Reset();
        tex_seg_raw.Reset();
        tex_semantic_mask.Reset();
        for (auto& rt : rt_mask_ema) {
            rt.Reset();
        }
        mask_ema_index = 0;
        mask_ema_valid = false;
        tex_bg_image.Reset();
        tex_lut.Reset();
        for (auto& p : cpu_upload_planes) {
            p.Reset();
        }
        cpu_upload_format = 0;
        cpu_upload_w = 0;
        cpu_upload_h = 0;
        for (auto& imp : import_slots) {
            imp.Reset();
        }
        for (auto& slot : output_pool) {
            slot.Reset();
        }
        staging_readback_tex.Reset();
        staging_readback_w = 0;
        staging_readback_h = 0;
        staging_readback_fmt = DXGI_FORMAT_UNKNOWN;
    }

    void ShutdownLocked() noexcept {
        ReleaseGpuWorkingResources();
        std::vector<uint8_t>{}.swap(fallback_cpu_buf);

        input_retire_fence.Reset();
        input_retire_seq = 0;
        mesh_ib.Reset();
        mesh_vb.Reset();
        cb_guided_cs.Reset();
        cb_nv12.Reset();
        cb_pass3.Reset();
        cb_kawase.Reset();
        cb_pass2.Reset();
        cb_pass1.Reset();
        bs_opaque.Reset();
        ds_disabled.Reset();
        rs_no_cull.Reset();
        point_clamp.Reset();
        linear_clamp.Reset();
        cs_guided_vert.Reset();
        cs_guided_horiz.Reset();
        ps_nv12_uv.Reset();
        ps_nv12_y.Reset();
        ps_pass3_composite.Reset();
        ps_kawase_up.Reset();
        ps_kawase_down_bg_premul.Reset();
        ps_kawase_down.Reset();
        ps_mask_ema.Reset();
        ps_pass2_reshape.Reset();
        ps_pass1_beauty.Reset();
        ps_prepass_skin_guided.Reset();
        ps_prepass_skin_down.Reset();
        ps_decode_rgb.Reset();
        mesh_input_layout.Reset();
        vs_mesh_warp.Reset();
        vs_fullscreen.Reset();

        context4.Reset();
        context.Reset();
        device5.Reset();
        device1.Reset();
        device.Reset();
        shared_dev_entry.reset();

        initialized = false;
        diag.initialized = false;
        diag.active_pool_slots = 0;
        diag.using_compute_guided_filter = false;
    }

    bool AttemptDeviceRecoveryLocked(std::string* out_error) {
        const HRESULT reason = device ? device->GetDeviceRemovedReason() : DXGI_ERROR_DEVICE_REMOVED;
        diag.last_error_code = static_cast<uint32_t>(reason);
        if (shared_dev_entry) {
            const uint64_t failed_gen = shared_dev_entry->generation;
            const LUID failed_luid = adapter_luid;
            ShutdownLocked();
            livekit::win::SharedD3d11DeviceManager::Instance().ReportDeviceRemoved(
                failed_luid, failed_gen);
        } else {
            ShutdownLocked();
        }
        ++diag.device_recovery_count;
        return CreateDeviceInternal(requested_luid_low, requested_luid_high, nullptr, out_error);
    }

    bool EnsureComputeTarget(
        ComputeTarget2D& ct,
        uint32_t w,
        uint32_t h,
        DXGI_FORMAT fmt,
        HRESULT& out_hr) {
        if (ct.texture && ct.width == w && ct.height == h && ct.format == fmt) {
            return true;
        }
        ct.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = (std::max)(1u, w);
        desc.Height = (std::max)(1u, h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = fmt;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;

        out_hr = device->CreateTexture2D(&desc, nullptr, &ct.texture);
        if (FAILED(out_hr) || !ct.texture) {
            return false;
        }
        out_hr = device->CreateUnorderedAccessView(ct.texture.Get(), nullptr, &ct.uav);
        if (FAILED(out_hr) || !ct.uav) {
            ct.Reset();
            return false;
        }
        out_hr = device->CreateShaderResourceView(ct.texture.Get(), nullptr, &ct.srv);
        if (FAILED(out_hr) || !ct.srv) {
            ct.Reset();
            return false;
        }
        ct.width = desc.Width;
        ct.height = desc.Height;
        ct.format = fmt;
        return true;
    }

    void UnbindComputeResources() noexcept {
        ID3D11ShaderResourceView* null_srvs[2] = {nullptr, nullptr};
        ID3D11UnorderedAccessView* null_uavs[1] = {nullptr};
        ID3D11Buffer* null_cbs[1] = {nullptr};
        context->CSSetShaderResources(0, 2, null_srvs);
        context->CSSetUnorderedAccessViews(0, 1, null_uavs, nullptr);
        context->CSSetConstantBuffers(0, 1, null_cbs);
        context->CSSetShader(nullptr, nullptr, 0);
    }

    bool EnsureRenderTarget(
        RenderTarget2D& rt,
        uint32_t w,
        uint32_t h,
        DXGI_FORMAT fmt,
        HRESULT& out_hr) {
        if (rt.texture && rt.width == w && rt.height == h && rt.format == fmt) {
            return true;
        }
        rt.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = (std::max)(1u, w);
        desc.Height = (std::max)(1u, h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = fmt;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        out_hr = device->CreateTexture2D(&desc, nullptr, &rt.texture);
        if (FAILED(out_hr) || !rt.texture) {
            return false;
        }
        out_hr = device->CreateRenderTargetView(rt.texture.Get(), nullptr, &rt.rtv);
        if (FAILED(out_hr) || !rt.rtv) {
            rt.Reset();
            return false;
        }
        out_hr = device->CreateShaderResourceView(rt.texture.Get(), nullptr, &rt.srv);
        if (FAILED(out_hr) || !rt.srv) {
            rt.Reset();
            return false;
        }
        rt.width = desc.Width;
        rt.height = desc.Height;
        rt.format = fmt;
        return true;
    }

    bool EnsureAndUploadDynamicTexture(
        DynamicTexture2D& tex,
        const uint8_t* data,
        uint32_t w,
        uint32_t h,
        uint32_t stride_bytes,
        uint64_t revision,
        DXGI_FORMAT fmt,
        HRESULT& out_hr) {
        if (!data || w == 0 || h == 0 || stride_bytes == 0) {
            return false;
        }
        const bool recreate =
            !tex.texture || tex.width != w || tex.height != h || tex.format != fmt;
        if (!recreate && revision != 0 && tex.revision == revision) {
            return true;
        }
        if (recreate) {
            tex.Reset();
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = w;
            desc.Height = h;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = fmt;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            out_hr = device->CreateTexture2D(&desc, nullptr, &tex.texture);
            if (FAILED(out_hr) || !tex.texture) {
                return false;
            }
            out_hr = device->CreateShaderResourceView(tex.texture.Get(), nullptr, &tex.srv);
            if (FAILED(out_hr) || !tex.srv) {
                tex.Reset();
                return false;
            }
            tex.width = w;
            tex.height = h;
            tex.format = fmt;
        }
        context->UpdateSubresource(tex.texture.Get(), 0, nullptr, data, stride_bytes, 0);
        tex.revision = revision;
        out_hr = S_OK;
        return true;
    }

    template <typename T>
    bool UpdateConstantBuffer(ID3D11Buffer* buf, const T& data, HRESULT& out_hr) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        out_hr = context->Map(buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(out_hr) || !mapped.pData) {
            return false;
        }
        std::memcpy(mapped.pData, &data, sizeof(T));
        context->Unmap(buf, 0);
        return true;
    }

    void SetViewport(uint32_t w, uint32_t h) noexcept {
        D3D11_VIEWPORT vp{};
        vp.TopLeftX = 0.0f;
        vp.TopLeftY = 0.0f;
        vp.Width = static_cast<float>(w);
        vp.Height = static_cast<float>(h);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        context->RSSetViewports(1, &vp);
    }

    void DrawFullscreen() noexcept {
        context->IASetInputLayout(nullptr);
        context->IASetVertexBuffers(0, 0, nullptr, nullptr, nullptr);
        context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs_fullscreen.Get(), nullptr, 0);
        context->Draw(3, 0);
    }

    void UnbindPixelSrvs() noexcept {
        ID3D11ShaderResourceView* nulls[6] = {
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
        context->PSSetShaderResources(0, 6, nulls);
    }

    OutputPoolSlot* AcquirePoolSlot(uint32_t w, uint32_t h, HRESULT& out_hr) {
        out_hr = S_OK;
        const uint32_t even_w = (std::max)(2u, w & ~1u);
        const uint32_t even_h = (std::max)(2u, h & ~1u);

        for (auto& slot : output_pool) {
            bool slot_discarded = false;
            if (slot.lease_state) {
                std::lock_guard<std::mutex> lock(slot.lease_state->mutex);
                if (slot.lease_state->in_use) {
                    continue;
                }
                bool gpu_reading = false;
                for (auto& r : slot.lease_state->readers) {
                    if (!r.fence) {
                        continue;
                    }
                    const uint64_t completed = r.fence->GetCompletedValue();
                    if (completed == UINT64_MAX) {
                        slot.lease_state->discard_texture = true;
                    } else if (completed >= r.value) {
                        r = {};
                    } else {
                        gpu_reading = true;
                    }
                }
                if (slot.lease_state->discard_texture) {
                    slot_discarded = true;
                    slot.lease_state->discard_texture = false;
                } else if (gpu_reading) {
                    continue;
                }
            }

            const bool need_recreate =
                !slot.texture_nv12 || slot.width != even_w || slot.height != even_h || slot_discarded;

            if (need_recreate) {
                slot.Reset();
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = even_w;
                desc.Height = even_h;
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_NV12;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

                out_hr = device->CreateTexture2D(&desc, nullptr, &slot.texture_nv12);
                if (FAILED(out_hr) || !slot.texture_nv12) {
                    slot.Reset();
                    return nullptr;
                }

                ComPtr<IDXGIResource> dxgi_res;
                out_hr = slot.texture_nv12.As(&dxgi_res);
                if (FAILED(out_hr) || !dxgi_res ||
                    FAILED(out_hr = dxgi_res->GetSharedHandle(&slot.shared_handle)) ||
                    !slot.shared_handle) {
                    slot.Reset();
                    return nullptr;
                }

                D3D11_RENDER_TARGET_VIEW_DESC rtv_y_desc{};
                rtv_y_desc.Format = DXGI_FORMAT_R8_UNORM;
                rtv_y_desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                out_hr = device->CreateRenderTargetView(
                    slot.texture_nv12.Get(), &rtv_y_desc, &slot.rtv_y);
                if (FAILED(out_hr) || !slot.rtv_y) {
                    slot.Reset();
                    return nullptr;
                }

                D3D11_RENDER_TARGET_VIEW_DESC rtv_uv_desc{};
                rtv_uv_desc.Format = DXGI_FORMAT_R8G8_UNORM;
                rtv_uv_desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                out_hr = device->CreateRenderTargetView(
                    slot.texture_nv12.Get(), &rtv_uv_desc, &slot.rtv_uv);
                if (FAILED(out_hr) || !slot.rtv_uv) {
                    slot.Reset();
                    return nullptr;
                }

                if (device5) {
                    out_hr = device5->CreateFence(
                        0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&slot.ready_fence));
                    if (FAILED(out_hr) || !slot.ready_fence ||
                        FAILED(out_hr = slot.ready_fence->CreateSharedHandle(
                            nullptr, GENERIC_ALL, nullptr, &slot.ready_fence_handle))) {
                        slot.Reset();
                        return nullptr;
                    }
                }

                slot.width = even_w;
                slot.height = even_h;
                slot.allocation_id = g_next_allocation_id.fetch_add(1u, std::memory_order_relaxed);
                slot.lease_state = std::make_shared<SlotLeaseState>();
                slot.release_proxy = new SlotReleaseProxy();
                slot.release_proxy->state = slot.lease_state;
                slot.release_proxy->texture_nv12 = slot.texture_nv12;
                slot.release_proxy->ready_fence = slot.ready_fence;
                slot.release_proxy->ready_fence_handle = slot.ready_fence_handle;
                slot.release_proxy->refcount.store(1u, std::memory_order_relaxed);
            }

            {
                std::lock_guard<std::mutex> lock(slot.lease_state->mutex);
                slot.lease_state->in_use = true;
            }
            uint32_t active_cnt = 0;
            for (const auto& s : output_pool) {
                if (s.texture_nv12) {
                    ++active_cnt;
                }
            }
            diag.active_pool_slots = active_cnt;
            return &slot;
        }

        ++diag.pool_exhausted_drops;
        return nullptr;
    }

    ImportedInputSlot* ImportNativeNv12(
        const lk_native_frame_descriptor& in_frame,
        HRESULT& out_hr) {
        out_hr = S_OK;
        for (auto& imp : import_slots) {
            if (imp.allocation_id == in_frame.allocation_id &&
                imp.raw_handle == in_frame.native_handle &&
                imp.width == in_frame.width &&
                imp.height == in_frame.height &&
                imp.texture) {
                return &imp;
            }
        }

        ImportedInputSlot& slot = import_slots[next_import_evict % kMaxPoolSlots];
        ++next_import_evict;
        slot.Reset();

        const HANDLE h_tex = reinterpret_cast<HANDLE>(in_frame.native_handle);
        out_hr = device->OpenSharedResource(h_tex, IID_PPV_ARGS(&slot.texture));
        if (FAILED(out_hr) && device1) {
            out_hr = device1->OpenSharedResource1(h_tex, IID_PPV_ARGS(&slot.texture));
        }
        if (FAILED(out_hr) || !slot.texture) {
            slot.Reset();
            return nullptr;
        }

        D3D11_TEXTURE2D_DESC desc{};
        slot.texture->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_NV12 ||
            desc.Width != in_frame.width ||
            desc.Height != in_frame.height) {
            out_hr = E_INVALIDARG;
            slot.Reset();
            return nullptr;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_y{};
        srv_y.Format = DXGI_FORMAT_R8_UNORM;
        srv_y.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_y.Texture2D.MipLevels = 1;
        out_hr = device->CreateShaderResourceView(slot.texture.Get(), &srv_y, &slot.srv_y);
        if (FAILED(out_hr) || !slot.srv_y) {
            slot.Reset();
            return nullptr;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_uv{};
        srv_uv.Format = DXGI_FORMAT_R8G8_UNORM;
        srv_uv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_uv.Texture2D.MipLevels = 1;
        out_hr = device->CreateShaderResourceView(slot.texture.Get(), &srv_uv, &slot.srv_uv);
        if (FAILED(out_hr) || !slot.srv_uv) {
            slot.Reset();
            return nullptr;
        }

        slot.allocation_id = in_frame.allocation_id;
        slot.raw_handle = in_frame.native_handle;
        slot.width = in_frame.width;
        slot.height = in_frame.height;
        return &slot;
    }

    bool WaitInputSync(
        ImportedInputSlot& slot,
        const lk_native_frame_descriptor& in_frame,
        HRESULT& out_hr) {
        out_hr = S_OK;
        if (in_frame.ready_sync.sync_kind != LK_NATIVE_SYNC_DX11_FENCE ||
            in_frame.ready_sync.handle == 0 ||
            in_frame.ready_sync.value == 0) {
            return true;
        }
        if (!device5 || !context4) {
            return true;
        }
        if (!slot.ready_fence || slot.raw_fence_handle != in_frame.ready_sync.handle) {
            slot.ready_fence.Reset();
            out_hr = device5->OpenSharedFence(
                reinterpret_cast<HANDLE>(in_frame.ready_sync.handle),
                IID_PPV_ARGS(&slot.ready_fence));
            if (FAILED(out_hr) || !slot.ready_fence) {
                return false;
            }
            slot.raw_fence_handle = in_frame.ready_sync.handle;
        }
        out_hr = context4->Wait(slot.ready_fence.Get(), in_frame.ready_sync.value);
        return SUCCEEDED(out_hr);
    }

    // Executes the PrePass + 3-Pass GPU pipeline on bound input SRVs (input_format: 0=RGBA, 1=NV12, 2=I420).
    // Final RGBA8 result is in `out_final_rt` (guaranteed valid on success, zero CPU readback).
    bool ExecuteThreePassPipeline(
        ID3D11ShaderResourceView* in_srv0,
        ID3D11ShaderResourceView* in_srv1,
        ID3D11ShaderResourceView* in_srv2,
        uint32_t input_format,
        uint32_t width,
        uint32_t height,
        int64_t frame_timestamp_us,
        uint32_t frame_rotation_degrees,
        const EffectFrameParams& params,
        RenderTarget2D*& out_final_rt,
        HRESULT& out_hr,
        std::string* out_error) {
        out_hr = S_OK;
        out_final_rt = nullptr;

        if (!EnsureRenderTarget(rt_pass1, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
            if (out_error) *out_error = "Failed to allocate Pass 1 RT";
            return false;
        }

        // Common rasterizer/depth/blend/sampler setup
        ID3D11SamplerState* samplers[2] = {linear_clamp.Get(), point_clamp.Get()};
        context->PSSetSamplers(0, 2, samplers);
        context->RSSetState(rs_no_cull.Get());
        context->OMSetDepthStencilState(ds_disabled.Get(), 0);
        const float blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        context->OMSetBlendState(bs_opaque.Get(), blend_factor, 0xffffffffu);

        const auto& beauty_cfg = params.config.beauty;
        const bool any_beauty_effect =
            beauty_cfg.enabled &&
            (std::clamp(beauty_cfg.smooth, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.whiten, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.rosiness, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.sharpen, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.backlight, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.under_eye, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.nasolabial, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.teeth_whiten, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.eye_brighten, 0.0f, 1.0f) > 1e-4f ||
             std::clamp(beauty_cfg.lut_strength, 0.0f, 1.0f) > 1e-4f);
        const bool any_bg_effect =
            (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
             params.config.virtual_background.mode == VirtualBackgroundMode::Image);
        if (!any_beauty_effect && !params.config.reshape.enabled && !any_bg_effect) {
            ReleaseIntermediateEffectTargetsLocked();
        }

        // Optional 2D LUT upload (only when beauty is active and revision changed)
        bool has_lut = false;
        uint32_t lut_grid = 64u;
        if (any_beauty_effect &&
            params.lut_image.rgba_data &&
            params.lut_image.width > 0 &&
            params.lut_image.height > 0 &&
            params.lut_image.stride_bytes >= params.lut_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_lut,
                    params.lut_image.rgba_data,
                    params.lut_image.width,
                    params.lut_image.height,
                    params.lut_image.stride_bytes,
                    params.lut_image.revision,
                    DXGI_FORMAT_R8G8B8A8_UNORM,
                    out_hr)) {
                has_lut = true;
                lut_grid = InferLutGridSize(params.lut_image);
            } else if (IsDeviceLostHr(out_hr, device.Get())) {
                return false;
            }
        }

        // Optional 256x144 RGBA8 semantic face mask upload (only when beauty is active and revision changed)
        bool has_semantic_mask = false;
        if (any_beauty_effect &&
            params.semantic_face_mask.rgba_data &&
            params.semantic_face_mask.width > 0 &&
            params.semantic_face_mask.height > 0 &&
            params.semantic_face_mask.stride_bytes >= params.semantic_face_mask.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_semantic_mask,
                    params.semantic_face_mask.rgba_data,
                    params.semantic_face_mask.width,
                    params.semantic_face_mask.height,
                    params.semantic_face_mask.stride_bytes,
                    params.semantic_face_mask.revision,
                    DXGI_FORMAT_R8G8B8A8_UNORM,
                    out_hr)) {
                has_semantic_mask = true;
            } else if (IsDeviceLostHr(out_hr, device.Get())) {
                return false;
            }
        }

        // ---------------------------------------------------------------------
        // PrePass + Pass 1: Async 640x360 Sample, Low-Freq Skin Base & Beauty
        // ---------------------------------------------------------------------
        {
            Pass1CBuffer cb1{};
            FillYuvMatrix(params.color_matrix, params.color_range, cb1);
            const auto& beauty = params.config.beauty;
            const float smooth_amt = std::clamp(beauty.smooth, 0.0f, 1.0f);
            const float whiten_amt = std::clamp(beauty.whiten, 0.0f, 1.0f);
            const float rosy_amt = std::clamp(beauty.rosiness, 0.0f, 1.0f);
            const float sharp_amt = std::clamp(beauty.sharpen, 0.0f, 1.0f);
            const float backlight_amt = std::clamp(beauty.backlight, 0.0f, 1.0f);
            const float under_eye_amt = std::clamp(beauty.under_eye, 0.0f, 1.0f);
            const float nasolabial_amt = std::clamp(beauty.nasolabial, 0.0f, 1.0f);
            const float under_eye_scale = (std::max)(under_eye_amt, nasolabial_amt);
            const float teeth_amt = std::clamp(beauty.teeth_whiten, 0.0f, 1.0f);
            const float eye_bright_amt = std::clamp(beauty.eye_brighten, 0.0f, 1.0f);
            const float est_noise = std::clamp(params.estimated_noise, 0.0f, 1.0f);

            cb1.beauty_params[0] = smooth_amt;
            cb1.beauty_params[1] = whiten_amt;
            cb1.beauty_params[2] = rosy_amt;
            cb1.beauty_params[3] = sharp_amt;
            cb1.lut_params[0] = std::clamp(beauty.lut_strength, 0.0f, 1.0f);
            cb1.lut_params[1] = static_cast<float>(lut_grid);
            cb1.lut_params[2] = has_lut ? 1.0f : 0.0f;
            cb1.lut_params[3] = static_cast<float>(input_format);
            cb1.frame_size[0] = static_cast<float>(width);
            cb1.frame_size[1] = static_cast<float>(height);
            cb1.frame_size[2] = 1.0f / static_cast<float>(width);
            cb1.frame_size[3] = 1.0f / static_cast<float>(height);

            uint32_t active_faces = 0;
            if (params.reshape_mesh) {
                active_faces = (std::min)(params.reshape_mesh->active_face_count, kMaxReshapeFaces);
                for (uint32_t f = 0; f < active_faces; ++f) {
                    const auto& prot = params.reshape_mesh->faces[f].protection;
                    const uint32_t b = f * 6u;
                    WriteEllipse(prot.left_eye, cb1.ellipses[b + 0], cb1.ellipse_trig[b + 0]);
                    WriteEllipse(prot.right_eye, cb1.ellipses[b + 1], cb1.ellipse_trig[b + 1]);
                    WriteEllipse(prot.left_brow, cb1.ellipses[b + 2], cb1.ellipse_trig[b + 2]);
                    WriteEllipse(prot.right_brow, cb1.ellipses[b + 3], cb1.ellipse_trig[b + 3]);
                    WriteEllipse(prot.mouth, cb1.ellipses[b + 4], cb1.ellipse_trig[b + 4]);
                    WriteEllipse(prot.nostrils, cb1.ellipses[b + 5], cb1.ellipse_trig[b + 5]);
                }
            }
            cb1.meta_counts[0] = active_faces;
            cb1.meta_counts[1] = beauty.enabled ? 1u : 0u;
            cb1.adv_params[0] = backlight_amt;
            cb1.adv_params[1] = under_eye_scale;
            cb1.adv_params[2] = teeth_amt;
            cb1.adv_params[3] = eye_bright_amt;
            cb1.adapt_params[0] = std::clamp(params.tracking_confidence_fade, 0.0f, 1.0f);
            cb1.adapt_params[1] = std::clamp(params.backlight_lift, 0.0f, 1.0f);
            cb1.adapt_params[2] = est_noise;
            cb1.adapt_params[3] = has_semantic_mask ? 1.0f : 0.0f;
            cb1.extra_flags[0] = 0.0f; // has_skin_lowfreq (set after PrePass)
            cb1.extra_flags[1] = ComputeFaceAreaScale(params.reshape_mesh);

            if (!UpdateConstantBuffer(cb_pass1.Get(), cb1, out_hr)) {
                return false;
            }

            // When input is YUV (NV12/I420) and multi-tap beauty filtering is active,
            // decode YUV->RGB once into rt_pass0_rgb so PS_Pass1_Beauty and PrePass
            // perform RGBA L1-cached reads instead of repeated YUV matrix multiplies.
            const bool need_pre_decode =
                (input_format != 0u) &&
                beauty.enabled &&
                (smooth_amt > 1e-4f || sharp_amt > 1e-4f || under_eye_scale > 1e-4f || eye_bright_amt > 1e-4f) &&
                ps_decode_rgb;

            ID3D11ShaderResourceView* p1_srv0 = in_srv0;
            ID3D11ShaderResourceView* p1_srv1 = in_srv1;
            ID3D11ShaderResourceView* p1_srv2 = in_srv2;
            bool cb1_dirty = false;
            if (need_pre_decode) {
                if (!EnsureRenderTarget(rt_pass0_rgb, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
                    if (out_error) *out_error = "Failed to allocate Pass 0 RGB decode RT";
                    return false;
                }
                ID3D11RenderTargetView* p0_rtvs[1] = {rt_pass0_rgb.rtv.Get()};
                context->OMSetRenderTargets(1, p0_rtvs, nullptr);
                SetViewport(width, height);
                ID3D11ShaderResourceView* p0_srvs[3] = {in_srv0, in_srv1, in_srv2};
                context->PSSetShaderResources(0, 3, p0_srvs);
                ID3D11Buffer* cbs[1] = {cb_pass1.Get()};
                context->PSSetConstantBuffers(0, 1, cbs);
                context->PSSetShader(ps_decode_rgb.Get(), nullptr, 0);
                DrawFullscreen();
                UnbindPixelSrvs();

                cb1.lut_params[3] = 0.0f; // RGBA
                if (!UpdateConstantBuffer(cb_pass1.Get(), cb1, out_hr)) {
                    return false;
                }
                p1_srv0 = rt_pass0_rgb.srv.Get();
                p1_srv1 = nullptr;
                p1_srv2 = nullptr;
            }

            // Optional zero-wait aspect-preserving async inference downsample (captures raw pre-effect frame)
            if (params.request_async_inference_sample && ps_prepass_skin_down) {
                uint32_t inf_w = kAsyncInferWidth;
                uint32_t inf_h = kAsyncInferHeight;
                ComputeAspectPreservingInferenceSize(width, height, kAsyncInferWidth, &inf_w, &inf_h);
                const uint32_t wslot = infer_write_slot & 1u;
                HRESULT inf_hr = S_OK;
                if (EnsureRenderTarget(
                        rt_infer_640x360, inf_w, inf_h,
                        DXGI_FORMAT_R8G8B8A8_UNORM, inf_hr) &&
                    EnsureInferStagingSlot(wslot, inf_w, inf_h, inf_hr)) {
                    ID3D11RenderTargetView* inf_rtvs[1] = {rt_infer_640x360.rtv.Get()};
                    context->OMSetRenderTargets(1, inf_rtvs, nullptr);
                    SetViewport(inf_w, inf_h);
                    ID3D11ShaderResourceView* inf_srvs[3] = {p1_srv0, p1_srv1, p1_srv2};
                    context->PSSetShaderResources(0, 3, inf_srvs);
                    ID3D11Buffer* cbs[1] = {cb_pass1.Get()};
                    context->PSSetConstantBuffers(0, 1, cbs);
                    context->PSSetShader(ps_prepass_skin_down.Get(), nullptr, 0);
                    DrawFullscreen();
                    UnbindPixelSrvs();
                    ID3D11RenderTargetView* null_rtv[1] = {nullptr};
                    context->OMSetRenderTargets(1, null_rtv, nullptr);

                    context->CopyResource(staging_infer[wslot].Get(), rt_infer_640x360.texture.Get());
                    staging_infer_pending[wslot] = true;
                    staging_infer_ts[wslot] = frame_timestamp_us;
                    staging_infer_rot[wslot] = frame_rotation_degrees;
                    infer_write_slot = wslot ^ 1u;
                } else if (IsDeviceLostHr(inf_hr, device.Get())) {
                    out_hr = inf_hr;
                    return false;
                }
            }

            // On-demand PrePass low-frequency variance-guided skin base (W/2 -> W/4).
            // Runs strictly on pre-reshape raw input; NEVER reuses Pass 3 post-reshape pyramid.
            bool has_skin_lowfreq = false;
            const bool need_skin_lowfreq =
                beauty.enabled &&
                (smooth_amt > 1e-4f || whiten_amt > 1e-4f || rosy_amt > 1e-4f ||
                 backlight_amt > 1e-4f || under_eye_amt > 1e-4f || nasolabial_amt > 1e-4f) &&
                ps_prepass_skin_down && ps_prepass_skin_guided;
            if (need_skin_lowfreq) {
                const uint32_t w2 = (std::max)(1u, width / 2u);
                const uint32_t h2 = (std::max)(1u, height / 2u);
                const uint32_t w4 = (std::max)(1u, width / 4u);
                const uint32_t h4 = (std::max)(1u, height / 4u);
                if (!EnsureRenderTarget(rt_skin_down_half, w2, h2, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr) ||
                    !EnsureRenderTarget(rt_skin_lowfreq, w4, h4, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
                    return false;
                }

                // Step 1: Downsample raw input -> W/2xH/2
                {
                    ID3D11RenderTargetView* d_rtvs[1] = {rt_skin_down_half.rtv.Get()};
                    context->OMSetRenderTargets(1, d_rtvs, nullptr);
                    SetViewport(w2, h2);
                    ID3D11ShaderResourceView* d_srvs[3] = {p1_srv0, p1_srv1, p1_srv2};
                    context->PSSetShaderResources(0, 3, d_srvs);
                    ID3D11Buffer* cbs[1] = {cb_pass1.Get()};
                    context->PSSetConstantBuffers(0, 1, cbs);
                    context->PSSetShader(ps_prepass_skin_down.Get(), nullptr, 0);
                    DrawFullscreen();
                    UnbindPixelSrvs();
                }

                // Step 2: 9-tap variance-preserving guided filter W/2 -> W/4
                {
                    KawaseCBuffer gcb{};
                    gcb.k_params[0] = 1.0f / static_cast<float>(w2);
                    gcb.k_params[1] = 1.0f / static_cast<float>(h2);
                    gcb.k_params[2] = 0.008f + 0.022f * smooth_amt + 0.015f * est_noise;
                    gcb.k_params[3] = 1.75f;
                    if (!UpdateConstantBuffer(cb_kawase.Get(), gcb, out_hr)) {
                        return false;
                    }
                    ID3D11RenderTargetView* g_rtvs[1] = {rt_skin_lowfreq.rtv.Get()};
                    context->OMSetRenderTargets(1, g_rtvs, nullptr);
                    SetViewport(w4, h4);
                    ID3D11ShaderResourceView* g_srvs[1] = {rt_skin_down_half.srv.Get()};
                    context->PSSetShaderResources(0, 1, g_srvs);
                    ID3D11Buffer* cbs[1] = {cb_kawase.Get()};
                    context->PSSetConstantBuffers(0, 1, cbs);
                    context->PSSetShader(ps_prepass_skin_guided.Get(), nullptr, 0);
                    DrawFullscreen();
                    UnbindPixelSrvs();
                }

                has_skin_lowfreq = true;
                cb1.extra_flags[0] = 1.0f;
                cb1_dirty = true;
            }

            if (cb1_dirty && !UpdateConstantBuffer(cb_pass1.Get(), cb1, out_hr)) {
                return false;
            }

            ID3D11RenderTargetView* rtvs[1] = {rt_pass1.rtv.Get()};
            context->OMSetRenderTargets(1, rtvs, nullptr);
            SetViewport(width, height);
            ID3D11ShaderResourceView* srvs[6] = {
                p1_srv0,
                p1_srv1,
                p1_srv2,
                has_lut ? tex_lut.srv.Get() : nullptr,
                has_skin_lowfreq ? rt_skin_lowfreq.srv.Get() : nullptr,
                has_semantic_mask ? tex_semantic_mask.srv.Get() : nullptr};
            context->PSSetShaderResources(0, 6, srvs);
            ID3D11Buffer* cbs[1] = {cb_pass1.Get()};
            context->PSSetConstantBuffers(0, 1, cbs);
            context->PSSetShader(ps_pass1_beauty.Get(), nullptr, 0);
            DrawFullscreen();
            UnbindPixelSrvs();
        }

        // ---------------------------------------------------------------------
        // Segmentation Mask Upload & Temporal EMA Stabilization (256x144)
        // ---------------------------------------------------------------------
        const bool need_bg =
            (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
             params.config.virtual_background.mode == VirtualBackgroundMode::Image);
        bool has_mask = false;
        RenderTarget2D* active_mask_rt = nullptr;
        if (need_bg &&
            params.segmentation_mask.data &&
            params.segmentation_mask.width > 0 &&
            params.segmentation_mask.height > 0 &&
            params.segmentation_mask.stride_bytes >= params.segmentation_mask.width) {
            if (EnsureAndUploadDynamicTexture(
                    tex_seg_raw,
                    params.segmentation_mask.data,
                    params.segmentation_mask.width,
                    params.segmentation_mask.height,
                    params.segmentation_mask.stride_bytes,
                    params.segmentation_mask.revision,
                    DXGI_FORMAT_R8_UNORM,
                    out_hr)) {
                const uint32_t mw = params.segmentation_mask.width;
                const uint32_t mh = params.segmentation_mask.height;
                if (!EnsureRenderTarget(rt_mask_ema[0], mw, mh, DXGI_FORMAT_R8_UNORM, out_hr) ||
                    !EnsureRenderTarget(rt_mask_ema[1], mw, mh, DXGI_FORMAT_R8_UNORM, out_hr)) {
                    return false;
                }
                const uint32_t curr_idx = mask_ema_index & 1u;
                const uint32_t prev_idx = curr_idx ^ 1u;
                const bool prev_valid =
                    mask_ema_valid &&
                    rt_mask_ema[prev_idx].width == mw &&
                    rt_mask_ema[prev_idx].height == mh;

                KawaseCBuffer kcb{};
                kcb.k_params[0] = 1.0f / static_cast<float>(mw);
                kcb.k_params[1] = 1.0f / static_cast<float>(mh);
                kcb.k_params[2] = 1.0f;
                kcb.k_params[3] = prev_valid ? 1.0f : 0.0f;
                if (!UpdateConstantBuffer(cb_kawase.Get(), kcb, out_hr)) {
                    return false;
                }

                ID3D11RenderTargetView* rtvs[1] = {rt_mask_ema[curr_idx].rtv.Get()};
                context->OMSetRenderTargets(1, rtvs, nullptr);
                SetViewport(mw, mh);
                ID3D11ShaderResourceView* srvs[2] = {
                    tex_seg_raw.srv.Get(),
                    prev_valid ? rt_mask_ema[prev_idx].srv.Get() : nullptr};
                context->PSSetShaderResources(0, 2, srvs);
                ID3D11Buffer* cbs[1] = {cb_kawase.Get()};
                context->PSSetConstantBuffers(0, 1, cbs);
                context->PSSetShader(ps_mask_ema.Get(), nullptr, 0);
                DrawFullscreen();
                UnbindPixelSrvs();

                active_mask_rt = &rt_mask_ema[curr_idx];
                mask_ema_index = prev_idx;
                mask_ema_valid = true;
                has_mask = true;
            } else if (IsDeviceLostHr(out_hr, device.Get())) {
                return false;
            }
        } else if (!need_bg || params.virtual_bg_privacy_shield) {
            mask_ema_valid = false;
        }

        // ---------------------------------------------------------------------
        // Pass 2: 264-Triangle Facial Reshape Mesh + Radial Eye Enlargement
        // Simultaneously warps Pass 1 color and segmentation mask (MRT).
        // ---------------------------------------------------------------------
        RenderTarget2D* post_pass2_color = &rt_pass1;
        RenderTarget2D* post_pass2_mask = active_mask_rt;

        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;

        if (run_reshape) {
            if (!EnsureRenderTarget(rt_pass2_color, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
                return false;
            }
            const uint32_t mask_rt_w = has_mask ? active_mask_rt->width : 1u;
            const uint32_t mask_rt_h = has_mask ? active_mask_rt->height : 1u;
            // Render warped mask at frame resolution (R8_UNORM) when active so mesh curves are razor-sharp.
            const uint32_t p2_mask_w = has_mask ? width : 1u;
            const uint32_t p2_mask_h = has_mask ? height : 1u;
            if (!EnsureRenderTarget(rt_pass2_mask, p2_mask_w, p2_mask_h, DXGI_FORMAT_R8_UNORM, out_hr)) {
                return false;
            }

            const uint32_t active_faces =
                (std::min)(params.reshape_mesh->active_face_count, kMaxReshapeFaces);

            auto draw_face_mesh = [&](
                const SolvedFaceMesh& face,
                uint32_t index_count,
                ID3D11ShaderResourceView* src_color_srv,
                ID3D11ShaderResourceView* src_mask_srv,
                bool include_eyes) -> bool {
                Pass2CBuffer cb2{};
                if (include_eyes) {
                    cb2.eye_warps[0][0] = face.left_eye.center_x;
                    cb2.eye_warps[0][1] = face.left_eye.center_y;
                    cb2.eye_warps[0][2] = face.left_eye.radius;
                    cb2.eye_warps[0][3] = face.left_eye.strength;
                    cb2.eye_warps[1][0] = face.right_eye.center_x;
                    cb2.eye_warps[1][1] = face.right_eye.center_y;
                    cb2.eye_warps[1][2] = face.right_eye.radius;
                    cb2.eye_warps[1][3] = face.right_eye.strength;
                }
                cb2.frame_info[0] = static_cast<float>(height) / static_cast<float>(width);
                cb2.frame_info[1] = has_mask ? 1.0f : 0.0f;
                if (!UpdateConstantBuffer(cb_pass2.Get(), cb2, out_hr)) {
                    return false;
                }

                D3D11_MAPPED_SUBRESOURCE vb_map{};
                out_hr = context->Map(mesh_vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &vb_map);
                if (FAILED(out_hr) || !vb_map.pData) {
                    return false;
                }
                std::memcpy(
                    vb_map.pData,
                    face.vertices.data(),
                    kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex));
                context->Unmap(mesh_vb.Get(), 0);

                // Note: If mask RT is smaller than color RT (when !has_mask -> 1x1), bind only color RTV
                // when !has_mask so D3D11 RTV size-match rule is always satisfied!
                if (has_mask) {
                    ID3D11RenderTargetView* rtvs[2] = {rt_pass2_color.rtv.Get(), rt_pass2_mask.rtv.Get()};
                    context->OMSetRenderTargets(2, rtvs, nullptr);
                } else {
                    ID3D11RenderTargetView* rtvs[1] = {rt_pass2_color.rtv.Get()};
                    context->OMSetRenderTargets(1, rtvs, nullptr);
                }
                SetViewport(width, height);

                const UINT stride = sizeof(ReshapeMeshVertex);
                const UINT offset = 0;
                ID3D11Buffer* vbs[1] = {mesh_vb.Get()};
                context->IASetInputLayout(mesh_input_layout.Get());
                context->IASetVertexBuffers(0, 1, vbs, &stride, &offset);
                context->IASetIndexBuffer(mesh_ib.Get(), DXGI_FORMAT_R16_UINT, 0);
                context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                context->VSSetShader(vs_mesh_warp.Get(), nullptr, 0);
                context->PSSetShader(ps_pass2_reshape.Get(), nullptr, 0);
                ID3D11Buffer* cbs[1] = {cb_pass2.Get()};
                context->PSSetConstantBuffers(0, 1, cbs);
                ID3D11ShaderResourceView* srvs[2] = {src_color_srv, src_mask_srv};
                context->PSSetShaderResources(0, 2, srvs);
                context->DrawIndexed(index_count, 0, 0);
                UnbindPixelSrvs();
                return true;
            };

            // Face 0 draws all 264 triangles (covering entire canvas via Ring 6).
            if (!draw_face_mesh(
                    params.reshape_mesh->faces[0],
                    kReshapeMeshIndexCount,
                    rt_pass1.srv.Get(),
                    has_mask ? active_mask_rt->srv.Get() : nullptr,
                    true)) {
                return false;
            }

            // Optional Face 1 (when max_faces == 2): copy Pass 2 result to ping-pong alt RT,
            // then draw Face 1's inner rings 0..5 (216 triangles = 648 indices) cleanly.
            if (active_faces > 1u && params.reshape_mesh->faces[1].has_deformation) {
                if (!EnsureRenderTarget(rt_pass2_alt_color, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
                    return false;
                }
                context->CopyResource(rt_pass2_alt_color.texture.Get(), rt_pass2_color.texture.Get());
                if (has_mask) {
                    if (!EnsureRenderTarget(rt_pass2_alt_mask, p2_mask_w, p2_mask_h, DXGI_FORMAT_R8_UNORM, out_hr)) {
                        return false;
                    }
                    context->CopyResource(rt_pass2_alt_mask.texture.Get(), rt_pass2_mask.texture.Get());
                }
                constexpr uint32_t kInnerRingsIndexCount =
                    (kReshapeMeshSectors + kReshapeMeshSectors * 2u * 4u) * 3u; // 648 indices (Rings 0..5)
                if (!draw_face_mesh(
                        params.reshape_mesh->faces[1],
                        kInnerRingsIndexCount,
                        rt_pass2_alt_color.srv.Get(),
                        has_mask ? rt_pass2_alt_mask.srv.Get() : nullptr,
                        true)) {
                    return false;
                }
            }

            (void)mask_rt_w;
            (void)mask_rt_h;
            post_pass2_color = &rt_pass2_color;
            if (has_mask) {
                post_pass2_mask = &rt_pass2_mask;
            }
        }

        // ---------------------------------------------------------------------
        // Pass 3: Dual-Kawase Blur Pyramid + Guided Bilateral Mask + Compositing
        // ---------------------------------------------------------------------
        const auto bg_mode = params.config.virtual_background.mode;
        if (bg_mode != VirtualBackgroundMode::Blur && bg_mode != VirtualBackgroundMode::Image) {
            out_final_rt = post_pass2_color;
            return true;
        }

        bool has_bg_image = false;
        if (bg_mode == VirtualBackgroundMode::Image &&
            params.background_image.rgba_data &&
            params.background_image.width > 0 &&
            params.background_image.height > 0 &&
            params.background_image.stride_bytes >= params.background_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_bg_image,
                    params.background_image.rgba_data,
                    params.background_image.width,
                    params.background_image.height,
                    params.background_image.stride_bytes,
                    params.background_image.revision,
                    DXGI_FORMAT_R8G8B8A8_UNORM,
                    out_hr)) {
                has_bg_image = true;
            } else if (IsDeviceLostHr(out_hr, device.Get())) {
                return false;
            }
        }

        // Dispatch CS_5_0 groupshared separable luma-guided bilateral mask refinement first
        // so both foreground-stripped Kawase down1 and Pass 3 composite share the refined mask.
        bool used_cs_guided = false;
        ID3D11ShaderResourceView* composite_mask_srv =
            (has_mask && post_pass2_mask) ? post_pass2_mask->srv.Get() : nullptr;
        if (has_mask && post_pass2_mask && cs_guided_horiz && cs_guided_vert && cb_guided_cs) {
            if (EnsureComputeTarget(cs_guided_tmp, width, height, DXGI_FORMAT_R8_UNORM, out_hr) &&
                EnsureComputeTarget(cs_guided_mask, width, height, DXGI_FORMAT_R8_UNORM, out_hr)) {
                GuidedCsCBuffer gcb{};
                gcb.dims[0] = width;
                gcb.dims[1] = height;
                gcb.params[0] = 1.0f / static_cast<float>(width);
                gcb.params[1] = 1.0f / static_cast<float>(height);
                gcb.params[2] = std::clamp(params.config.virtual_background.edge_feather, 0.0f, 1.0f);
                gcb.params[3] = 50.0f; // 1 / 0.020f
                if (UpdateConstantBuffer(cb_guided_cs.Get(), gcb, out_hr)) {
                    ID3D11RenderTargetView* null_rtvs[2] = {nullptr, nullptr};
                    context->OMSetRenderTargets(2, null_rtvs, nullptr);
                    UnbindPixelSrvs();

                    const UINT gx = (width + 15u) / 16u;
                    const UINT gy = (height + 15u) / 16u;
                    ID3D11SamplerState* cs_samps[1] = {linear_clamp.Get()};
                    ID3D11Buffer* cs_cbs[1] = {cb_guided_cs.Get()};
                    context->CSSetSamplers(0, 1, cs_samps);
                    context->CSSetConstantBuffers(0, 1, cs_cbs);

                    // Horizontal separable pass
                    ID3D11ShaderResourceView* h_srvs[2] = {
                        post_pass2_color->srv.Get(), post_pass2_mask->srv.Get()};
                    ID3D11UnorderedAccessView* h_uavs[1] = {cs_guided_tmp.uav.Get()};
                    context->CSSetShader(cs_guided_horiz.Get(), nullptr, 0);
                    context->CSSetShaderResources(0, 2, h_srvs);
                    context->CSSetUnorderedAccessViews(0, 1, h_uavs, nullptr);
                    context->Dispatch(gx, gy, 1u);

                    // Vertical separable pass + smoothstep feathering
                    ID3D11UnorderedAccessView* null_uav[1] = {nullptr};
                    context->CSSetUnorderedAccessViews(0, 1, null_uav, nullptr);
                    ID3D11ShaderResourceView* v_srvs[2] = {
                        post_pass2_color->srv.Get(), cs_guided_tmp.srv.Get()};
                    ID3D11UnorderedAccessView* v_uavs[1] = {cs_guided_mask.uav.Get()};
                    context->CSSetShader(cs_guided_vert.Get(), nullptr, 0);
                    context->CSSetShaderResources(0, 2, v_srvs);
                    context->CSSetUnorderedAccessViews(0, 1, v_uavs, nullptr);
                    context->Dispatch(gx, gy, 1u);

                    UnbindComputeResources();
                    composite_mask_srv = cs_guided_mask.srv.Get();
                    used_cs_guided = true;
                    diag.using_compute_guided_filter = true;
                }
            } else if (IsDeviceLostHr(out_hr, device.Get())) {
                return false;
            }
        }

        // Run Dual-Kawase pyramid for Blur mode (or as graceful fallback if Image not yet loaded).
        // When has_mask is active, use PS_KawaseDownBgPremul on layer 1 to strip foreground halo bleed.
        const bool privacy_shield_active = params.virtual_bg_privacy_shield && !has_mask;
        const float eff_blur_strength = privacy_shield_active
            ? 1.0f
            : std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);
        const bool need_kawase = (bg_mode == VirtualBackgroundMode::Blur) || !has_bg_image;
        bool blur_premul_bg = false;
        if (need_kawase) {
            const uint32_t w2 = (std::max)(1u, width / 2u);
            const uint32_t h2 = (std::max)(1u, height / 2u);
            const uint32_t w4 = (std::max)(1u, width / 4u);
            const uint32_t h4 = (std::max)(1u, height / 4u);
            const uint32_t w8 = (std::max)(1u, width / 8u);
            const uint32_t h8 = (std::max)(1u, height / 8u);

            if (!EnsureRenderTarget(rt_kawase_down1, w2, h2, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr) ||
                !EnsureRenderTarget(rt_kawase_down2, w4, h4, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr) ||
                !EnsureRenderTarget(rt_kawase_down3, w8, h8, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr) ||
                !EnsureRenderTarget(rt_kawase_up2, w4, h4, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr) ||
                !EnsureRenderTarget(rt_kawase_up1, w2, h2, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
                return false;
            }

            const float blur_scale = 0.75f + 1.50f * eff_blur_strength;

            auto run_kawase = [&](
                ID3D11PixelShader* ps,
                ID3D11ShaderResourceView* src_srv0,
                ID3D11ShaderResourceView* src_srv1,
                RenderTarget2D& dst_rt,
                float scale) -> bool {
                KawaseCBuffer kcb{};
                kcb.k_params[0] = 1.0f / static_cast<float>(dst_rt.width);
                kcb.k_params[1] = 1.0f / static_cast<float>(dst_rt.height);
                kcb.k_params[2] = scale;
                if (!UpdateConstantBuffer(cb_kawase.Get(), kcb, out_hr)) {
                    return false;
                }
                ID3D11RenderTargetView* rtvs[1] = {dst_rt.rtv.Get()};
                context->OMSetRenderTargets(1, rtvs, nullptr);
                SetViewport(dst_rt.width, dst_rt.height);
                ID3D11ShaderResourceView* srvs[2] = {src_srv0, src_srv1};
                context->PSSetShaderResources(0, 2, srvs);
                ID3D11Buffer* cbs[1] = {cb_kawase.Get()};
                context->PSSetConstantBuffers(0, 1, cbs);
                context->PSSetShader(ps, nullptr, 0);
                DrawFullscreen();
                UnbindPixelSrvs();
                return true;
            };

            const bool use_bg_premul =
                has_mask && composite_mask_srv != nullptr && ps_kawase_down_bg_premul;
            blur_premul_bg = use_bg_premul;

            if (!run_kawase(
                    use_bg_premul ? ps_kawase_down_bg_premul.Get() : ps_kawase_down.Get(),
                    post_pass2_color->srv.Get(),
                    use_bg_premul ? composite_mask_srv : nullptr,
                    rt_kawase_down1,
                    blur_scale) ||
                !run_kawase(ps_kawase_down.Get(), rt_kawase_down1.srv.Get(), nullptr, rt_kawase_down2, blur_scale) ||
                !run_kawase(ps_kawase_down.Get(), rt_kawase_down2.srv.Get(), nullptr, rt_kawase_down3, blur_scale) ||
                !run_kawase(ps_kawase_up.Get(), rt_kawase_down3.srv.Get(), nullptr, rt_kawase_up2, blur_scale) ||
                !run_kawase(ps_kawase_up.Get(), rt_kawase_up2.srv.Get(), nullptr, rt_kawase_up1, blur_scale)) {
                return false;
            }
        }

        if (!EnsureRenderTarget(rt_pass3_rgba, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, out_hr)) {
            return false;
        }

        Pass3CBuffer cb3{};
        cb3.bg_params[0] = static_cast<float>(static_cast<int32_t>(bg_mode));
        cb3.bg_params[1] = eff_blur_strength;
        cb3.bg_params[2] = std::clamp(params.config.virtual_background.edge_feather, 0.0f, 1.0f);
        cb3.bg_params[3] = has_mask ? 1.0f : 0.0f;
        cb3.tex_info[0] = static_cast<float>(width);
        cb3.tex_info[1] = static_cast<float>(height);
        cb3.tex_info[2] = static_cast<float>(post_pass2_mask ? post_pass2_mask->width : width);
        cb3.tex_info[3] = static_cast<float>(post_pass2_mask ? post_pass2_mask->height : height);

        // Aspect-cover UV transform for virtual background image
        cb3.bg_uv_xform[0] = 1.0f;
        cb3.bg_uv_xform[1] = 1.0f;
        cb3.bg_uv_xform[2] = 0.0f;
        cb3.bg_uv_xform[3] = 0.0f;
        if (has_bg_image) {
            const float frame_ar = static_cast<float>(width) / static_cast<float>(height);
            const float bg_ar = static_cast<float>(tex_bg_image.width) / static_cast<float>(tex_bg_image.height);
            if (bg_ar > frame_ar) {
                const float sx = frame_ar / bg_ar;
                cb3.bg_uv_xform[0] = sx;
                cb3.bg_uv_xform[2] = 0.5f * (1.0f - sx);
            } else if (bg_ar < frame_ar) {
                const float sy = bg_ar / frame_ar;
                cb3.bg_uv_xform[1] = sy;
                cb3.bg_uv_xform[3] = 0.5f * (1.0f - sy);
            }
        }
        cb3.flags[0] = has_bg_image ? 1.0f : 0.0f;
        cb3.flags[1] = used_cs_guided ? 1.0f : 0.0f;
        cb3.flags[2] = params.virtual_bg_privacy_shield ? 1.0f : 0.0f;
        cb3.flags[3] = blur_premul_bg ? 1.0f : 0.0f;

        if (!UpdateConstantBuffer(cb_pass3.Get(), cb3, out_hr)) {
            return false;
        }

        ID3D11RenderTargetView* rtvs[1] = {rt_pass3_rgba.rtv.Get()};
        context->OMSetRenderTargets(1, rtvs, nullptr);
        SetViewport(width, height);
        ID3D11ShaderResourceView* srvs[4] = {
            post_pass2_color->srv.Get(),
            composite_mask_srv,
            need_kawase ? rt_kawase_up1.srv.Get() : nullptr,
            has_bg_image ? tex_bg_image.srv.Get() : nullptr};
        context->PSSetShaderResources(0, 4, srvs);
        ID3D11Buffer* cbs[1] = {cb_pass3.Get()};
        context->PSSetConstantBuffers(0, 1, cbs);
        context->PSSetShader(ps_pass3_composite.Get(), nullptr, 0);
        DrawFullscreen();
        UnbindPixelSrvs();

        out_final_rt = &rt_pass3_rgba;
        return true;
    }

    bool EncodeFinalRgbaToPooledNv12(
        const RenderTarget2D& final_rgba,
        uint32_t color_matrix,
        uint32_t color_range,
        uint32_t rotation_degrees,
        int64_t timestamp_us,
        lk_native_frame_path output_path,
        lk_native_frame_descriptor* out_frame,
        HRESULT& out_hr,
        std::string* out_error) {
        out_hr = S_OK;
        OutputPoolSlot* slot = AcquirePoolSlot(final_rgba.width, final_rgba.height, out_hr);
        if (!slot) {
            if (out_error) {
                *out_error = FAILED(out_hr)
                    ? "Failed to allocate DX11_SHARED_NV12 pool slot"
                    : "DX11_SHARED_NV12 pool exhausted (all 4 slots retained)";
            }
            return false;
        }

        Nv12CBuffer cb{};
        cb.nv12_params[0] = 1.0f / static_cast<float>(slot->width);
        cb.nv12_params[1] = 1.0f / static_cast<float>(slot->height);
        cb.nv12_params[2] = static_cast<float>(color_matrix == 0 ? 1u : color_matrix);
        cb.nv12_params[3] = (color_range == 2u) ? 1.0f : 0.0f;
        if (!UpdateConstantBuffer(cb_nv12.Get(), cb, out_hr)) {
            if (slot->lease_state) {
                std::lock_guard<std::mutex> lock(slot->lease_state->mutex);
                slot->lease_state->in_use = false;
            }
            return false;
        }

        // Encode Y plane (W x H)
        {
            ID3D11RenderTargetView* rtvs[1] = {slot->rtv_y.Get()};
            context->OMSetRenderTargets(1, rtvs, nullptr);
            SetViewport(slot->width, slot->height);
            ID3D11ShaderResourceView* srvs[1] = {final_rgba.srv.Get()};
            context->PSSetShaderResources(0, 1, srvs);
            ID3D11Buffer* cbs[1] = {cb_nv12.Get()};
            context->PSSetConstantBuffers(0, 1, cbs);
            context->PSSetShader(ps_nv12_y.Get(), nullptr, 0);
            DrawFullscreen();
        }

        // Encode UV plane (W/2 x H/2)
        {
            ID3D11RenderTargetView* rtvs[1] = {slot->rtv_uv.Get()};
            context->OMSetRenderTargets(1, rtvs, nullptr);
            SetViewport(slot->width / 2u, slot->height / 2u);
            context->PSSetShader(ps_nv12_uv.Get(), nullptr, 0);
            DrawFullscreen();
            UnbindPixelSrvs();
            ID3D11RenderTargetView* null_rtv[1] = {nullptr};
            context->OMSetRenderTargets(1, null_rtv, nullptr);
        }

        // Signal GPU ready fence (non-blocking)
        uint64_t ready_seq = 0;
        if (context4 && slot->ready_fence) {
            ready_seq = ++slot->ready_sequence;
            out_hr = context4->Signal(slot->ready_fence.Get(), ready_seq);
            if (FAILED(out_hr)) {
                if (slot->lease_state) {
                    std::lock_guard<std::mutex> lock(slot->lease_state->mutex);
                    slot->lease_state->in_use = false;
                }
                return false;
            }
        }
        context->Flush();

        slot->release_proxy->refcount.fetch_add(1u, std::memory_order_relaxed);

        lk_native_frame_descriptor desc{};
        desc.struct_size = sizeof(desc);
        desc.frame_kind = LK_NATIVE_FRAME_DX11_SHARED_NV12;
        desc.path = static_cast<uint32_t>(output_path);
        desc.width = slot->width;
        desc.height = slot->height;
        desc.rotation_degrees = rotation_degrees;
        desc.color_matrix = color_matrix;
        desc.color_range = color_range;
        desc.timestamp_us = timestamp_us;
        desc.allocation_id = slot->allocation_id;
        desc.adapter_luid_low = adapter_luid.LowPart;
        desc.adapter_luid_high = adapter_luid.HighPart;
        desc.native_handle = reinterpret_cast<uintptr_t>(slot->shared_handle);
        desc.ready_sync.struct_size = sizeof(desc.ready_sync);
        desc.ready_sync.sync_kind =
            slot->ready_fence_handle ? LK_NATIVE_SYNC_DX11_FENCE : LK_NATIVE_SYNC_NONE;
        desc.ready_sync.handle = reinterpret_cast<uintptr_t>(slot->ready_fence_handle);
        desc.ready_sync.value = ready_seq;
        desc.ready_sync.fd = -1;
        desc.release_fn = &ReleasePooledFrameCallback;
        desc.release_owner = slot->release_proxy;

        *out_frame = desc;
        return true;
    }

    bool UploadCpuFrameToSrvs(
        const cohavora_video_cpu_frame_v1& in_frame,
        ID3D11ShaderResourceView*& out_srv0,
        ID3D11ShaderResourceView*& out_srv1,
        ID3D11ShaderResourceView*& out_srv2,
        uint32_t& out_fmt_code,
        HRESULT& out_hr,
        std::string* out_error) {
        out_hr = S_OK;
        out_srv0 = nullptr;
        out_srv1 = nullptr;
        out_srv2 = nullptr;

        if (in_frame.width < 2u || in_frame.height < 2u) {
            if (out_error) *out_error = "Invalid CPU frame dimensions";
            return false;
        }

        const uint32_t cap = in_frame.format_cap;
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
            if (in_frame.plane_count < 1 || !in_frame.planes[0].data ||
                in_frame.planes[0].stride_bytes < in_frame.width * 4u) {
                if (out_error) *out_error = "Invalid CPU RGBA plane";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    DXGI_FORMAT_R8G8B8A8_UNORM,
                    out_hr)) {
                return false;
            }
            out_srv0 = cpu_upload_planes[0].srv.Get();
            out_fmt_code = 0u;
            return true;
        }

        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 2 ||
                !in_frame.planes[0].data || !in_frame.planes[1].data ||
                in_frame.planes[0].stride_bytes < in_frame.width ||
                in_frame.planes[1].stride_bytes < cw * 2u) {
                if (out_error) *out_error = "Invalid CPU NV12 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    DXGI_FORMAT_R8_UNORM,
                    out_hr) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[1],
                    in_frame.planes[1].data,
                    cw,
                    ch,
                    in_frame.planes[1].stride_bytes,
                    0,
                    DXGI_FORMAT_R8G8_UNORM,
                    out_hr)) {
                return false;
            }
            out_srv0 = cpu_upload_planes[0].srv.Get();
            out_srv1 = cpu_upload_planes[1].srv.Get();
            out_fmt_code = 1u;
            return true;
        }

        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 3 ||
                !in_frame.planes[0].data || !in_frame.planes[1].data || !in_frame.planes[2].data ||
                in_frame.planes[0].stride_bytes < in_frame.width ||
                in_frame.planes[1].stride_bytes < cw ||
                in_frame.planes[2].stride_bytes < cw) {
                if (out_error) *out_error = "Invalid CPU I420 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    DXGI_FORMAT_R8_UNORM,
                    out_hr) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[1],
                    in_frame.planes[1].data,
                    cw,
                    ch,
                    in_frame.planes[1].stride_bytes,
                    0,
                    DXGI_FORMAT_R8_UNORM,
                    out_hr) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[2],
                    in_frame.planes[2].data,
                    cw,
                    ch,
                    in_frame.planes[2].stride_bytes,
                    0,
                    DXGI_FORMAT_R8_UNORM,
                    out_hr)) {
                return false;
            }
            out_srv0 = cpu_upload_planes[0].srv.Get();
            out_srv1 = cpu_upload_planes[1].srv.Get();
            out_srv2 = cpu_upload_planes[2].srv.Get();
            out_fmt_code = 2u;
            return true;
        }

        if (out_error) *out_error = "Unsupported CPU pixel format";
        return false;
    }
};

Dx11EffectRenderer::Dx11EffectRenderer() : impl_(std::make_unique<Impl>()) {}
Dx11EffectRenderer::~Dx11EffectRenderer() = default;

bool Dx11EffectRenderer::Initialize(
    uint32_t adapter_luid_low,
    int32_t adapter_luid_high,
    std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
    impl_->requested_luid_low = adapter_luid_low;
    impl_->requested_luid_high = adapter_luid_high;
    return impl_->CreateDeviceInternal(adapter_luid_low, adapter_luid_high, nullptr, out_error);
}

bool Dx11EffectRenderer::InitializeWithDevice(void* d3d11_device, std::string* out_error) {
    if (!d3d11_device) {
        if (out_error) *out_error = "Null ID3D11Device pointer";
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
    return impl_->CreateDeviceInternal(
        0, 0, static_cast<ID3D11Device*>(d3d11_device), out_error);
}

void Dx11EffectRenderer::Shutdown() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
}

bool Dx11EffectRenderer::IsInitialized() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->initialized;
}

void Dx11EffectRenderer::ReleaseFallbackBuffers() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->staging_readback_tex.Reset();
    impl_->staging_readback_w = 0;
    impl_->staging_readback_h = 0;
    impl_->staging_readback_fmt = DXGI_FORMAT_UNKNOWN;
    std::vector<uint8_t>{}.swap(impl_->fallback_cpu_buf);
    impl_->ReleaseAsyncInferResourcesLocked();
}

void Dx11EffectRenderer::ResetTemporalState() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->mask_ema_valid = false;
    impl_->mask_ema_index = 0;
    impl_->staging_infer_pending = {false, false};
}

bool Dx11EffectRenderer::PollAsyncInferenceCpuFrame(
    cohavora_video_cpu_frame_v1* out_lowres_frame,
    std::vector<uint8_t>& out_storage) {
    if (!out_lowres_frame) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized || !impl_->context) {
        return false;
    }
    if (!impl_->staging_infer_pending[0] && !impl_->staging_infer_pending[1]) {
        return false;
    }

    auto ctx_lock = impl_->LockSharedContextIfNeeded();
    // Prefer the most recently submitted slot if ready; otherwise fall back to the older pending slot.
    const uint32_t newest = (impl_->infer_write_slot ^ 1u) & 1u;
    const uint32_t older = impl_->infer_write_slot & 1u;
    const uint32_t order[2] = {newest, older};

    for (uint32_t slot : order) {
        if (!impl_->staging_infer_pending[slot] || !impl_->staging_infer[slot]) {
            continue;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT hr = impl_->context->Map(
            impl_->staging_infer[slot].Get(),
            0,
            D3D11_MAP_READ,
            D3D11_MAP_FLAG_DO_NOT_WAIT,
            &mapped);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING) {
            continue;
        }
        if (FAILED(hr) || !mapped.pData) {
            impl_->staging_infer_pending[slot] = false;
            continue;
        }

        const uint32_t slot_w = impl_->staging_infer_w[slot];
        const uint32_t slot_h = impl_->staging_infer_h[slot];
        if (slot_w == 0u || slot_h == 0u) {
            impl_->context->Unmap(impl_->staging_infer[slot].Get(), 0);
            impl_->staging_infer_pending[slot] = false;
            continue;
        }
        const uint32_t row_bytes = slot_w * 4u;
        out_storage.resize(size_t{row_bytes} * slot_h);
        const uint8_t* src_ptr = static_cast<const uint8_t*>(mapped.pData);
        for (uint32_t y = 0; y < slot_h; ++y) {
            std::memcpy(
                out_storage.data() + size_t{y} * row_bytes,
                src_ptr + size_t{y} * mapped.RowPitch,
                row_bytes);
        }
        impl_->context->Unmap(impl_->staging_infer[slot].Get(), 0);

        impl_->staging_infer_pending[slot] = false;
        if (slot == newest) {
            // Supersede any older unpolled slot so callers never see timestamps go backwards.
            impl_->staging_infer_pending[older] = false;
        }

        *out_lowres_frame = cohavora_video_cpu_frame_v1{};
        out_lowres_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
        out_lowres_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_lowres_frame->width = slot_w;
        out_lowres_frame->height = slot_h;
        out_lowres_frame->rotation_degrees = impl_->staging_infer_rot[slot];
        out_lowres_frame->plane_count = 1u;
        out_lowres_frame->timestamp_us = impl_->staging_infer_ts[slot];
        out_lowres_frame->planes[0].data = out_storage.data();
        out_lowres_frame->planes[0].stride_bytes = row_bytes;
        out_lowres_frame->planes[0].width_samples = slot_w;
        out_lowres_frame->planes[0].height_samples = slot_h;
        out_lowres_frame->planes[0].reserved = 0;
        return true;
    }

    return false;
}

bool Dx11EffectRenderer::ReinitializeAfterDeviceLoss(std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->AttemptDeviceRecoveryLocked(out_error);
}

EffectRenderDiagnostics Dx11EffectRenderer::GetDiagnostics() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->diag;
}

bool Dx11EffectRenderer::GetLastInputRetirementToken(lk_native_sync_token* out_token) const noexcept {
    if (!out_token) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized || !impl_->input_retire_fence || impl_->input_retire_seq == 0) {
        return false;
    }
    *out_token = lk_native_sync_token{};
    out_token->struct_size = sizeof(lk_native_sync_token);
    out_token->sync_kind = LK_NATIVE_SYNC_DX11_FENCE;
    out_token->handle = reinterpret_cast<uintptr_t>(impl_->input_retire_fence.Get());
    out_token->value = impl_->input_retire_seq;
    out_token->fd = -1;
    return true;
}

bool Dx11EffectRenderer::ProcessNativeFrame(
    const lk_native_frame_descriptor& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }
    if (in_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        in_frame.frame_kind != LK_NATIVE_FRAME_DX11_SHARED_NV12 ||
        in_frame.native_handle == 0 ||
        in_frame.width < 2u || in_frame.height < 2u) {
        if (out_error) *out_error = "Invalid DX11_SHARED_NV12 input descriptor";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "Dx11EffectRenderer not initialized";
        return false;
    }

    if ((in_frame.adapter_luid_low != 0 || in_frame.adapter_luid_high != 0) &&
        (in_frame.adapter_luid_low != impl_->adapter_luid.LowPart ||
         in_frame.adapter_luid_high != impl_->adapter_luid.HighPart)) {
        if (out_error) *out_error = "Adapter LUID mismatch for DX11_SHARED_NV12 input";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        HRESULT hr = S_OK;
        {
            auto ctx_lock = impl_->LockSharedContextIfNeeded();
            ImportedInputSlot* imported = impl_->ImportNativeNv12(in_frame, hr);
            if (!imported) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                if (out_error && out_error->empty()) *out_error = "OpenSharedResource failed";
                return false;
            }

            if (!impl_->WaitInputSync(*imported, in_frame, hr)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                if (out_error) *out_error = "Wait on input ready_sync failed";
                return false;
            }

            RenderTarget2D* final_rgba = nullptr;
            if (!impl_->ExecuteThreePassPipeline(
                    imported->srv_y.Get(),
                    imported->srv_uv.Get(),
                    nullptr,
                    1u, // NV12
                    in_frame.width,
                    in_frame.height,
                    in_frame.timestamp_us,
                    in_frame.rotation_degrees,
                    params,
                    final_rgba,
                    hr,
                    out_error)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                return false;
            }

            if (!impl_->EncodeFinalRgbaToPooledNv12(
                    *final_rgba,
                    params.color_matrix,
                    params.color_range,
                    in_frame.rotation_degrees,
                    in_frame.timestamp_us,
                    params.output_path,
                    out_frame,
                    hr,
                    out_error)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                return false;
            }

            if (impl_->context4 && impl_->input_retire_fence) {
                const uint64_t seq = ++impl_->input_retire_seq;
                impl_->context4->Signal(impl_->input_retire_fence.Get(), seq);
            }
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.native_zero_copy_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

bool Dx11EffectRenderer::ProcessCpuToNative(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "Dx11EffectRenderer not initialized";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        HRESULT hr = S_OK;
        {
            auto ctx_lock = impl_->LockSharedContextIfNeeded();
            ID3D11ShaderResourceView* srv0 = nullptr;
            ID3D11ShaderResourceView* srv1 = nullptr;
            ID3D11ShaderResourceView* srv2 = nullptr;
            uint32_t fmt_code = 0;
            if (!impl_->UploadCpuFrameToSrvs(
                    in_frame, srv0, srv1, srv2, fmt_code, hr, out_error)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                return false;
            }

            RenderTarget2D* final_rgba = nullptr;
            if (!impl_->ExecuteThreePassPipeline(
                    srv0, srv1, srv2, fmt_code,
                    in_frame.width, in_frame.height,
                    in_frame.timestamp_us, in_frame.rotation_degrees,
                    params, final_rgba, hr, out_error)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                return false;
            }

            if (!impl_->EncodeFinalRgbaToPooledNv12(
                    *final_rgba,
                    params.color_matrix,
                    params.color_range,
                    in_frame.rotation_degrees,
                    in_frame.timestamp_us,
                    params.output_path,
                    out_frame,
                    hr,
                    out_error)) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                return false;
            }

            if (impl_->context4 && impl_->input_retire_fence) {
                const uint64_t seq = ++impl_->input_retire_seq;
                impl_->context4->Signal(impl_->input_retire_fence.Get(), seq);
            }
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

bool Dx11EffectRenderer::ProcessCpuToCpuFallback(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    cohavora_video_cpu_frame_v1* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "Dx11EffectRenderer not initialized";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        HRESULT hr = S_OK;
        auto ctx_lock = impl_->LockSharedContextIfNeeded();
        ID3D11ShaderResourceView* srv0 = nullptr;
        ID3D11ShaderResourceView* srv1 = nullptr;
        ID3D11ShaderResourceView* srv2 = nullptr;
        uint32_t fmt_code = 0;
        if (!impl_->UploadCpuFrameToSrvs(
                in_frame, srv0, srv1, srv2, fmt_code, hr, out_error)) {
            if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
            if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                    continue;
                }
            }
            impl_->diag.last_error_code = static_cast<uint32_t>(hr);
            return false;
        }

        RenderTarget2D* final_rgba = nullptr;
        if (!impl_->ExecuteThreePassPipeline(
                srv0, srv1, srv2, fmt_code,
                in_frame.width, in_frame.height,
                in_frame.timestamp_us, in_frame.rotation_degrees,
                params, final_rgba, hr, out_error)) {
            if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
            if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                    continue;
                }
            }
            impl_->diag.last_error_code = static_cast<uint32_t>(hr);
            return false;
        }

        // Lazy staging texture allocation ONLY on explicit CPU fallback path.
        if (!impl_->staging_readback_tex ||
            impl_->staging_readback_w != final_rgba->width ||
            impl_->staging_readback_h != final_rgba->height ||
            impl_->staging_readback_fmt != DXGI_FORMAT_R8G8B8A8_UNORM) {
            impl_->staging_readback_tex.Reset();
            D3D11_TEXTURE2D_DESC sd{};
            sd.Width = final_rgba->width;
            sd.Height = final_rgba->height;
            sd.MipLevels = 1;
            sd.ArraySize = 1;
            sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.SampleDesc.Count = 1;
            sd.Usage = D3D11_USAGE_STAGING;
            sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            hr = impl_->device->CreateTexture2D(&sd, nullptr, &impl_->staging_readback_tex);
            if (FAILED(hr) || !impl_->staging_readback_tex) {
                if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
                if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                    if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                        continue;
                    }
                }
                impl_->diag.last_error_code = static_cast<uint32_t>(hr);
                if (out_error) *out_error = "Failed to allocate lazy staging texture";
                return false;
            }
            impl_->staging_readback_w = final_rgba->width;
            impl_->staging_readback_h = final_rgba->height;
            impl_->staging_readback_fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
        }

        impl_->context->CopyResource(
            impl_->staging_readback_tex.Get(), final_rgba->texture.Get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = impl_->context->Map(impl_->staging_readback_tex.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            if (ctx_lock.owns_lock()) { ctx_lock.unlock(); }
            if (attempt == 0 && IsDeviceLostHr(hr, impl_->device.Get())) {
                if (impl_->AttemptDeviceRecoveryLocked(out_error)) {
                    continue;
                }
            }
            impl_->diag.last_error_code = static_cast<uint32_t>(hr);
            if (out_error) *out_error = "Staging Map failed";
            return false;
        }

        const uint32_t dst_w = final_rgba->width;
        const uint32_t dst_h = final_rgba->height;
        const uint32_t row_bytes = dst_w * 4u;
        const uint8_t* src_ptr = static_cast<const uint8_t*>(mapped.pData);

        if (out_frame->planes[0].data != nullptr &&
            out_frame->planes[0].stride_bytes >= row_bytes &&
            out_frame->planes[0].height_samples >= dst_h) {
            uint8_t* dst_ptr = out_frame->planes[0].data;
            for (uint32_t y = 0; y < dst_h; ++y) {
                std::memcpy(dst_ptr + size_t{y} * out_frame->planes[0].stride_bytes,
                            src_ptr + size_t{y} * mapped.RowPitch,
                            row_bytes);
            }
        } else {
            impl_->fallback_cpu_buf.resize(size_t{row_bytes} * dst_h);
            for (uint32_t y = 0; y < dst_h; ++y) {
                std::memcpy(impl_->fallback_cpu_buf.data() + size_t{y} * row_bytes,
                            src_ptr + size_t{y} * mapped.RowPitch,
                            row_bytes);
            }
            out_frame->planes[0].data = impl_->fallback_cpu_buf.data();
            out_frame->planes[0].stride_bytes = row_bytes;
            out_frame->planes[0].width_samples = dst_w;
            out_frame->planes[0].height_samples = dst_h;
        }
        impl_->context->Unmap(impl_->staging_readback_tex.Get(), 0);

        out_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_frame->width = dst_w;
        out_frame->height = dst_h;
        out_frame->rotation_degrees = in_frame.rotation_degrees;
        out_frame->plane_count = 1u;
        out_frame->timestamp_us = in_frame.timestamp_us;

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        ++impl_->diag.cpu_readback_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

} // namespace cohavora::plugin
