// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "dx11_types.h"
#include "dx11_color_conversion.h"
#include <cstdint>
#include <dxgi1_2.h>
#include <memory>
#include <mutex>
#if defined(LIVEKIT_DX11_MODULE_INSPECTION)
#include "src/render/modules/dx11_inspection_hooks.h"
#endif

namespace livekit {
namespace dx11 {

class Dx11Renderer {
public:
    Dx11Renderer();
    ~Dx11Renderer();

    Dx11Renderer(const Dx11Renderer&) = delete;
    Dx11Renderer& operator=(const Dx11Renderer&) = delete;

    bool Initialize(HWND hwnd, int width, int height);
    void Cleanup();

    enum class SwapModel : std::uint32_t {
        Discard = 0,
        FlipDiscard = 1,
        FlipSequential = 2,
    };

    struct PresentTiming {
        UINT present_count = 0;
        HRESULT present_hr = S_OK;
        std::int64_t draw_submit_us = -1;
        std::int64_t present_block_us = -1;
    };

    static SwapModel ResolveSwapModelFromEnv() noexcept;

#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
    static void SetForcedInitializationFailure(bool enabled);
    static void SetForcedSwapModelFailureMask(std::uint32_t mask) noexcept;
#endif
#if defined(LIVEKIT_DX11_MODULE_INSPECTION)
    void SetPresentHook(lk_render_dx11_before_present hook, void* context) noexcept;
#endif

    bool Resize(int width, int height);

    bool BeginFrame(float r = 0.0706f, float g = 0.0784f, float b = 0.1020f, float a = 1.0f); // #12141a
    void SetViewport(int x, int y, int width, int height);
    void SetClip(int left, int top, int right, int bottom);
    void SetYuvColorSpace(const render::RenderColorSpace& color_space);
    void SetRotation(VideoRotation rotation);
    struct SolidInstance {
        float ndc_rect[4]{};
        float color[4]{};
    };

    void DrawQuad(PixelFormatType format, ID3D11ShaderResourceView* const* srvs, UINT count,
                  const float* modulation = nullptr, bool opaque = true);
    void DrawSolidQuad(float r, float g, float b, float a = 1.0f);
    void DrawSolidQuadsInstanced(const SolidInstance* instances, UINT count);
    void DrawPremultipliedOverlay(ID3D11ShaderResourceView* srv, const float* modulation = nullptr);
    bool EndFrame(bool vsync = true);
    bool EndFrameDirty(bool vsync, const RECT* dirty_rects, UINT dirty_count);
    HRESULT last_present_result() const { return last_present_result_; }
    SwapModel requested_swap_model() const noexcept { return requested_swap_model_; }
    SwapModel active_swap_model() const noexcept { return active_swap_model_; }
    UINT swap_chain_flags() const noexcept { return swap_chain_flags_; }
    bool supports_frame_statistics() const noexcept { return active_swap_model_ != SwapModel::Discard; }
    PresentTiming last_present_timing() const noexcept { return last_present_timing_; }
    bool PollFrameStatistics(HRESULT& out_hr, DXGI_FRAME_STATISTICS& out_stats) const;

    ID3D11Device* device() const { return device_.Get(); }
    ID3D11DeviceContext* context() const { return context_.Get(); }
    bool is_initialized() const { return initialized_; }

    int width() const { return width_; }
    int height() const { return height_; }

private:
    // Callers must hold render_mutex_. These helpers make all failure paths
    // non-recursive with respect to the public locking API.
    bool InitializeLocked(HWND hwnd, int width, int height);
    void CleanupLocked();
    bool CreateDeviceAndSwapChain(HWND hwnd, int width, int height);
    bool CreateRenderTarget();
    bool CreateShadersAndPipeline();
    bool SetDrawColor(float r, float g, float b, float a, bool opaque = true);

private:
    HWND hwnd_{nullptr};
    int width_{0};
    int height_{0};
    bool initialized_{false};
    HRESULT last_present_result_{S_OK};
    SwapModel requested_swap_model_{SwapModel::FlipDiscard};
    SwapModel active_swap_model_{SwapModel::Discard};
    UINT swap_chain_flags_{0};
    HANDLE frame_latency_waitable_{nullptr};
    bool has_presented_since_resize_{false};
    std::int64_t frame_begin_us_{0};
    PresentTiming last_present_timing_{};
    mutable std::mutex render_mutex_;
#if defined(LIVEKIT_DX11_MODULE_INSPECTION)
    lk_render_dx11_before_present before_present_hook_ = nullptr;
    void* present_hook_context_ = nullptr;
#endif

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain> swap_chain_;
    ComPtr<IDXGISwapChain1> swap_chain1_;
    ComPtr<ID3D11RenderTargetView> render_target_view_;

    // Pipeline state and shaders
    ComPtr<ID3D11VertexShader> vertex_shader_;
    ComPtr<ID3D11InputLayout> input_layout_;
    ComPtr<ID3D11VertexShader> vs_solid_instanced_;
    ComPtr<ID3D11InputLayout> solid_instanced_layout_;
    ComPtr<ID3D11PixelShader> ps_solid_instanced_;
    ComPtr<ID3D11Buffer> solid_instance_buffer_;
    UINT solid_instance_capacity_{0};

    ComPtr<ID3D11PixelShader> ps_i420_;
    ComPtr<ID3D11PixelShader> ps_nv12_;
    ComPtr<ID3D11PixelShader> ps_rgba_;
    ComPtr<ID3D11PixelShader> ps_solid_color_;

    ComPtr<ID3D11Buffer> vertex_buffer_;
    ComPtr<ID3D11SamplerState> sampler_state_;
    ComPtr<ID3D11RasterizerState> rasterizer_state_;
    ComPtr<ID3D11BlendState> overlay_blend_state_;
    ComPtr<ID3D11Buffer> yuv_conversion_buffer_;
    ComPtr<ID3D11Buffer> frame_transform_buffer_;
    ComPtr<ID3D11Buffer> solid_color_buffer_;
};

} // namespace dx11
} // namespace livekit
