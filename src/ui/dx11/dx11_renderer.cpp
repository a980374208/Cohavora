// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "dx11_renderer.h"
#include "dx11_shader_bytecode.h"
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <dxgi1_4.h>
#include <string>

namespace livekit {
namespace dx11 {

namespace {
#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
std::atomic<bool> g_force_initialization_failure{false};
std::atomic<std::uint32_t> g_forced_swap_model_failure_mask{0};
#endif

std::int64_t SteadyNowUs() noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct FrameTransformConstants {
    int rotation = 0;
    float padding[3]{};
};

struct SolidColorConstants {
    float color[4]{};
    float opaque = 1;
    float padding[3]{};
};
} // namespace

Dx11Renderer::Dx11Renderer() = default;

Dx11Renderer::~Dx11Renderer() {
    Cleanup();
}

bool Dx11Renderer::Initialize(HWND hwnd, int width, int height) {
    std::lock_guard<std::mutex> lock(render_mutex_);
    return InitializeLocked(hwnd, width, height);
}

bool Dx11Renderer::InitializeLocked(HWND hwnd, int width, int height) {
    if (initialized_) {
        return true;
    }

    // Retry is supported after any failed initialization. Start with no stale
    // COM state rather than leaving a partially-created renderer behind.
    CleanupLocked();

    if (!hwnd || width <= 0 || height <= 0) {
        return false;
    }

#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
    if (g_force_initialization_failure.load(std::memory_order_relaxed)) {
        return false;
    }
#endif

    hwnd_ = hwnd;
    width_ = width;
    height_ = height;

    if (!CreateDeviceAndSwapChain(hwnd, width, height)) {
        CleanupLocked();
        return false;
    }

    if (!CreateRenderTarget()) {
        CleanupLocked();
        return false;
    }

    if (!CreateShadersAndPipeline()) {
        CleanupLocked();
        return false;
    }

    initialized_ = true;
    last_present_result_ = S_OK;
    return true;
}

void Dx11Renderer::Cleanup() {
    std::lock_guard<std::mutex> lock(render_mutex_);
    CleanupLocked();
}

void Dx11Renderer::CleanupLocked() {
    initialized_ = false;

    if (context_) {
        context_->ClearState();
    }

    render_target_view_.Reset();
    if (frame_latency_waitable_) {
        CloseHandle(frame_latency_waitable_);
        frame_latency_waitable_ = nullptr;
    }
    swap_chain1_.Reset();
    swap_chain_.Reset();

    vertex_shader_.Reset();
    input_layout_.Reset();
    vs_solid_instanced_.Reset();
    solid_instanced_layout_.Reset();
    ps_solid_instanced_.Reset();
    solid_instance_buffer_.Reset();
    solid_instance_capacity_ = 0;
    ps_i420_.Reset();
    ps_nv12_.Reset();
    ps_rgba_.Reset();
    ps_solid_color_.Reset();
    vertex_buffer_.Reset();
    sampler_state_.Reset();
    overlay_blend_state_.Reset();
    rasterizer_state_.Reset();
    yuv_conversion_buffer_.Reset();
    frame_transform_buffer_.Reset();
    solid_color_buffer_.Reset();

    // Keep the immediate context until every child resource is released so
    // Flush can retire D3D11's deferred destruction before the device closes.
    if (context_) {
        context_->Flush();
    }
    context_.Reset();
    device_.Reset();
    hwnd_ = nullptr;
    width_ = 0;
    height_ = 0;
    requested_swap_model_ = SwapModel::FlipDiscard;
    active_swap_model_ = SwapModel::Discard;
    swap_chain_flags_ = 0;
    has_presented_since_resize_ = false;
    frame_begin_us_ = 0;
    last_present_timing_ = {};
}

Dx11Renderer::SwapModel Dx11Renderer::ResolveSwapModelFromEnv() noexcept {
    char buffer[64]{};
    const DWORD len = GetEnvironmentVariableA(
        "COHAVORA_DX11_SWAP_MODEL", buffer, static_cast<DWORD>(sizeof(buffer)));
    if (len == 0 || len >= sizeof(buffer)) {
        return SwapModel::FlipDiscard;
    }
    std::size_t begin = 0;
    std::size_t end = static_cast<std::size_t>(len);
    while (begin < end && std::isspace(static_cast<unsigned char>(buffer[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(buffer[end - 1]))) {
        --end;
    }
    std::string value;
    value.reserve(end - begin);
    for (std::size_t i = begin; i < end; ++i) {
        value.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(buffer[i]))));
    }
    if (value == "discard") {
        return SwapModel::Discard;
    }
    if (value == "flip_sequential") {
        return SwapModel::FlipSequential;
    }
    return SwapModel::FlipDiscard;
}

#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
void Dx11Renderer::SetForcedInitializationFailure(bool enabled) {
    g_force_initialization_failure.store(enabled, std::memory_order_relaxed);
}
void Dx11Renderer::SetForcedSwapModelFailureMask(std::uint32_t mask) noexcept {
    g_forced_swap_model_failure_mask.store(mask, std::memory_order_relaxed);
}
#endif

#if defined(LIVEKIT_DX11_MODULE_INSPECTION)
void Dx11Renderer::SetPresentHook(lk_render_dx11_before_present hook, void* context) noexcept {
    before_present_hook_ = hook;
    present_hook_context_ = context;
}
#endif

bool Dx11Renderer::CreateDeviceAndSwapChain(HWND hwnd, int width, int height) {
    UINT createDeviceFlags = 0;
#if defined(_DEBUG)
    createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL featureLevel;

    HRESULT hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createDeviceFlags,
        featureLevels,
        static_cast<UINT>(sizeof(featureLevels) / sizeof(featureLevels[0])),
        D3D11_SDK_VERSION,
        device_.GetAddressOf(),
        &featureLevel,
        context_.GetAddressOf()
    );

    if (FAILED(hr) && (createDeviceFlags & D3D11_CREATE_DEVICE_DEBUG)) {
        // Retry without debug flag (SDK debug layer may not be installed on some machines)
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            0,
            featureLevels,
            static_cast<UINT>(sizeof(featureLevels) / sizeof(featureLevels[0])),
            D3D11_SDK_VERSION,
            device_.GetAddressOf(),
            &featureLevel,
            context_.GetAddressOf()
        );
    }

    if (FAILED(hr) || !device_ || !context_) {
        return false;
    }

    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory> factory;
    if (FAILED(device_.As(&dxgi_device)) ||
        FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())))) {
        return false;
    }

    ComPtr<IDXGIFactory2> factory2;
    (void)factory.As(&factory2);

    requested_swap_model_ = ResolveSwapModelFromEnv();
    std::array<SwapModel, 3> candidates{};
    std::size_t candidate_count = 0;
    if (requested_swap_model_ == SwapModel::FlipDiscard) {
        candidates = {SwapModel::FlipDiscard, SwapModel::FlipSequential, SwapModel::Discard};
        candidate_count = 3;
    } else if (requested_swap_model_ == SwapModel::FlipSequential) {
        candidates = {SwapModel::FlipSequential, SwapModel::Discard, SwapModel::Discard};
        candidate_count = 2;
    } else {
        candidates = {SwapModel::Discard, SwapModel::Discard, SwapModel::Discard};
        candidate_count = 1;
    }

#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
    const auto failure_mask = g_forced_swap_model_failure_mask.load(std::memory_order_relaxed);
#endif

    for (std::size_t i = 0; i < candidate_count; ++i) {
        const SwapModel model = candidates[i];
#if defined(LIVEKIT_DX11_FAILURE_INJECTION)
        if ((failure_mask & (std::uint32_t{1} << static_cast<std::uint32_t>(model))) != 0u) {
            continue;
        }
#endif
        if (model == SwapModel::FlipDiscard || model == SwapModel::FlipSequential) {
            if (!factory2) {
                continue;
            }
            DXGI_SWAP_CHAIN_DESC1 sd1 = {};
            sd1.Width = static_cast<UINT>(width);
            sd1.Height = static_cast<UINT>(height);
            sd1.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd1.Stereo = FALSE;
            sd1.SampleDesc.Count = 1;
            sd1.SampleDesc.Quality = 0;
            sd1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd1.BufferCount = 2;
            sd1.Scaling = DXGI_SCALING_STRETCH;
            sd1.SwapEffect = (model == SwapModel::FlipDiscard)
                ? DXGI_SWAP_EFFECT_FLIP_DISCARD
                : DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            sd1.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            ComPtr<IDXGISwapChain1> sc1;
            const std::array<UINT, 2> flag_attempts = {
                DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT,
                0u
            };
            for (const UINT attempt_flags : flag_attempts) {
                sd1.Flags = attempt_flags;
                sc1.Reset();
                if (SUCCEEDED(factory2->CreateSwapChainForHwnd(
                        device_.Get(), hwnd, &sd1, nullptr, nullptr, sc1.GetAddressOf())) && sc1) {
                    swap_chain1_ = sc1;
                    swap_chain_ = sc1;
                    active_swap_model_ = model;
                    swap_chain_flags_ = sd1.Flags;
                    if ((sd1.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) != 0u) {
                        ComPtr<IDXGISwapChain2> sc2;
                        if (SUCCEEDED(sc1.As(&sc2)) && sc2) {
                            (void)sc2->SetMaximumFrameLatency(1);
                            frame_latency_waitable_ = sc2->GetFrameLatencyWaitableObject();
                        }
                    }
                    break;
                }
            }
            if (swap_chain_) {
                break;
            }
        } else {
            DXGI_SWAP_CHAIN_DESC sd = {};
            sd.BufferCount = 2;
            sd.BufferDesc.Width = static_cast<UINT>(width);
            sd.BufferDesc.Height = static_cast<UINT>(height);
            sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.BufferDesc.RefreshRate.Numerator = 60;
            sd.BufferDesc.RefreshRate.Denominator = 1;
            sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd.OutputWindow = hwnd;
            sd.SampleDesc.Count = 1;
            sd.SampleDesc.Quality = 0;
            sd.Windowed = TRUE;
            sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            sd.Flags = 0;
            if (SUCCEEDED(factory->CreateSwapChain(
                    device_.Get(), &sd, swap_chain_.GetAddressOf())) && swap_chain_) {
                active_swap_model_ = SwapModel::Discard;
                swap_chain_flags_ = sd.Flags;
                break;
            }
        }
    }

    if (!swap_chain_) {
        return false;
    }

    (void)factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    return true;
}

bool Dx11Renderer::CreateRenderTarget() {
    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = swap_chain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()));
    if (FAILED(hr)) {
        return false;
    }

    hr = device_->CreateRenderTargetView(backBuffer.Get(), nullptr, render_target_view_.GetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    return true;
}

bool Dx11Renderer::CreateShadersAndPipeline() {
    // 1. Create Vertex Shader from build-time precompiled DXBC (avoids loading D3DCOMPILER_47.dll at runtime)
    HRESULT hr = device_->CreateVertexShader(
        kVertexShaderBytecode.data(),
        kVertexShaderBytecode.size(),
        nullptr,
        vertex_shader_.GetAddressOf());
    if (FAILED(hr)) return false;

    // 2. Create Input Layout
    D3D11_INPUT_ELEMENT_DESC layoutDesc[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
    };
    hr = device_->CreateInputLayout(
        layoutDesc,
        static_cast<UINT>(sizeof(layoutDesc) / sizeof(layoutDesc[0])),
        kVertexShaderBytecode.data(),
        kVertexShaderBytecode.size(),
        input_layout_.GetAddressOf()
    );
    if (FAILED(hr)) return false;

    // 3. Create format-specific Pixel Shaders from precompiled DXBC
    hr = device_->CreatePixelShader(
        kPixelShaderI420Bytecode.data(),
        kPixelShaderI420Bytecode.size(),
        nullptr,
        ps_i420_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = device_->CreatePixelShader(
        kPixelShaderNV12Bytecode.data(),
        kPixelShaderNV12Bytecode.size(),
        nullptr,
        ps_nv12_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = device_->CreatePixelShader(
        kPixelShaderRGBABytecode.data(),
        kPixelShaderRGBABytecode.size(),
        nullptr,
        ps_rgba_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = device_->CreatePixelShader(
        kPixelShaderSolidColorBytecode.data(),
        kPixelShaderSolidColorBytecode.size(),
        nullptr,
        ps_solid_color_.GetAddressOf());
    if (FAILED(hr)) return false;

    // 3b. Precompiled instanced solid-quad shaders for batched chrome/tiles
    hr = device_->CreateVertexShader(
        kVertexShaderSolidInstancedBytecode.data(),
        kVertexShaderSolidInstancedBytecode.size(),
        nullptr,
        vs_solid_instanced_.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_INPUT_ELEMENT_DESC instLayoutDesc[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0 },
        { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
    };
    hr = device_->CreateInputLayout(
        instLayoutDesc,
        static_cast<UINT>(sizeof(instLayoutDesc) / sizeof(instLayoutDesc[0])),
        kVertexShaderSolidInstancedBytecode.data(),
        kVertexShaderSolidInstancedBytecode.size(),
        solid_instanced_layout_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = device_->CreatePixelShader(
        kPixelShaderSolidInstancedBytecode.data(),
        kPixelShaderSolidInstancedBytecode.size(),
        nullptr,
        ps_solid_instanced_.GetAddressOf());
    if (FAILED(hr)) return false;

    // 4. Create Quad vertex buffer (Triangle Strip covering [-1, 1])
    Vertex vertices[] = {
        { -1.0f,  1.0f, 0.0f, 0.0f, 0.0f }, // Top-left
        {  1.0f,  1.0f, 0.0f, 1.0f, 0.0f }, // Top-right
        { -1.0f, -1.0f, 0.0f, 0.0f, 1.0f }, // Bottom-left
        {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f }  // Bottom-right
    };

    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.ByteWidth = static_cast<UINT>(sizeof(vertices));
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = vertices;
    hr = device_->CreateBuffer(&bd, &initData, vertex_buffer_.GetAddressOf());
    if (FAILED(hr)) return false;

    // 5. Create linear sampler (Linear Clamp)
    D3D11_SAMPLER_DESC sampDesc = {};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampDesc.MinLOD = 0;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;
    hr = device_->CreateSamplerState(&sampDesc, sampler_state_.GetAddressOf());
    if (FAILED(hr)) return false;

    // 6. Rasterizer state (no backface culling)
    D3D11_RASTERIZER_DESC rastDesc = {};
    rastDesc.FillMode = D3D11_FILL_SOLID;
    rastDesc.CullMode = D3D11_CULL_NONE;
    rastDesc.DepthClipEnable = FALSE;
    rastDesc.ScissorEnable = TRUE;
    hr = device_->CreateRasterizerState(&rastDesc, rasterizer_state_.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_BLEND_DESC blend{};
    auto& target = blend.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = D3D11_BLEND_ONE;
    target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp = D3D11_BLEND_OP_ADD;
    target.SrcBlendAlpha = D3D11_BLEND_ONE;
    target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = device_->CreateBlendState(&blend, overlay_blend_state_.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_BUFFER_DESC conversion_desc = {};
    conversion_desc.Usage = D3D11_USAGE_DYNAMIC;
    conversion_desc.ByteWidth = static_cast<UINT>(sizeof(YuvColorConversion));
    conversion_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    conversion_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device_->CreateBuffer(&conversion_desc, nullptr, yuv_conversion_buffer_.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_BUFFER_DESC transform_desc = {};
    transform_desc.Usage = D3D11_USAGE_DYNAMIC;
    transform_desc.ByteWidth = static_cast<UINT>(sizeof(FrameTransformConstants));
    transform_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    transform_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device_->CreateBuffer(&transform_desc, nullptr, frame_transform_buffer_.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_BUFFER_DESC solid_color_desc = {};
    solid_color_desc.Usage = D3D11_USAGE_DYNAMIC;
    solid_color_desc.ByteWidth = static_cast<UINT>(sizeof(SolidColorConstants));
    solid_color_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    solid_color_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device_->CreateBuffer(&solid_color_desc, nullptr, solid_color_buffer_.GetAddressOf());
    if (FAILED(hr)) return false;

    return true;
}

bool Dx11Renderer::Resize(int width, int height) {
    std::lock_guard<std::mutex> lock(render_mutex_);
    if (!initialized_ || width <= 0 || height <= 0) return false;
    if (width == width_ && height == height_) return true;

    context_->OMSetRenderTargets(0, nullptr, nullptr);
    render_target_view_.Reset();

    HRESULT hr = swap_chain_->ResizeBuffers(
        0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, swap_chain_flags_);
    if (FAILED(hr)) {
        CleanupLocked();
        return false;
    }

    width_ = width;
    height_ = height;
    has_presented_since_resize_ = false;
    if (!CreateRenderTarget()) {
        CleanupLocked();
        return false;
    }
    return true;
}

bool Dx11Renderer::BeginFrame(float r, float g, float b, float a) {
    std::lock_guard<std::mutex> lock(render_mutex_);
    if (!initialized_ || !context_ || !render_target_view_) return false;
    if (frame_latency_waitable_) {
        (void)WaitForSingleObjectEx(frame_latency_waitable_, 50, TRUE);
    }
    frame_begin_us_ = SteadyNowUs();

    float clearColor[4] = { r, g, b, a };
    context_->ClearRenderTargetView(render_target_view_.Get(), clearColor);

    ID3D11RenderTargetView* rtvs[] = { render_target_view_.Get() };
    context_->OMSetRenderTargets(1, rtvs, nullptr);

    // Bind base pipeline state
    UINT stride = sizeof(Vertex);
    UINT offset = 0;
    context_->IASetVertexBuffers(0, 1, vertex_buffer_.GetAddressOf(), &stride, &offset);
    context_->IASetInputLayout(input_layout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    context_->RSSetState(rasterizer_state_.Get());
    SetClip(0, 0, width_, height_);

    ID3D11SamplerState* samplers[] = { sampler_state_.Get() };
    context_->PSSetSamplers(0, 1, samplers);
    return true;
}

void Dx11Renderer::SetViewport(int x, int y, int width, int height) {
    if (!context_) return;
    D3D11_VIEWPORT vp;
    vp.TopLeftX = static_cast<FLOAT>(x);
    vp.TopLeftY = static_cast<FLOAT>(y);
    vp.Width = static_cast<FLOAT>(width);
    vp.Height = static_cast<FLOAT>(height);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
}

void Dx11Renderer::SetYuvColorSpace(const render::RenderColorSpace& color_space) {
    if (!context_ || !yuv_conversion_buffer_) return;

    const auto conversion = MakeYuvColorConversion(color_space);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(yuv_conversion_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, &conversion, sizeof(conversion));
    context_->Unmap(yuv_conversion_buffer_.Get(), 0);

    ID3D11Buffer* buffers[] = { yuv_conversion_buffer_.Get() };
    context_->PSSetConstantBuffers(0, 1, buffers);
}

void Dx11Renderer::SetRotation(VideoRotation rotation) {
    if (!context_ || !frame_transform_buffer_) return;

    FrameTransformConstants constants;
    constants.rotation = static_cast<int>(rotation);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(frame_transform_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    context_->Unmap(frame_transform_buffer_.Get(), 0);

    ID3D11Buffer* buffers[] = { frame_transform_buffer_.Get() };
    context_->VSSetConstantBuffers(1, 1, buffers);
}

void Dx11Renderer::SetClip(int left, int top, int right, int bottom) {
    if (!context_) return;
    const D3D11_RECT clip{left, top, right, bottom};
    context_->RSSetScissorRects(1, &clip);
}

void Dx11Renderer::DrawQuad(PixelFormatType format, ID3D11ShaderResourceView* const* srvs, UINT count,
        const float* modulation, bool opaque) {
    if (!context_ || !srvs || count == 0) return;
    if (!(modulation ? SetDrawColor(modulation[0], modulation[1], modulation[2], modulation[3], opaque)
                     : SetDrawColor(1, 1, 1, 1, opaque))) return;

    switch (format) {
    case PixelFormatType::I420:
        context_->PSSetShader(ps_i420_.Get(), nullptr, 0);
        break;
    case PixelFormatType::NV12:
        context_->PSSetShader(ps_nv12_.Get(), nullptr, 0);
        break;
    case PixelFormatType::RGBA:
        context_->PSSetShader(ps_rgba_.Get(), nullptr, 0);
        break;
    default:
        return;
    }

    context_->PSSetShaderResources(0, count, srvs);
    context_->OMSetBlendState(overlay_blend_state_.Get(), nullptr, 0xffffffff);
    context_->Draw(4, 0);
    context_->OMSetBlendState(nullptr, nullptr, 0xffffffff);

    // Unbind SRVs to avoid pipeline state hazards
    ID3D11ShaderResourceView* nullSrvs[3] = { nullptr, nullptr, nullptr };
    context_->PSSetShaderResources(0, count, nullSrvs);
}

bool Dx11Renderer::SetDrawColor(float r, float g, float b, float a, bool opaque) {
    if (!context_ || !solid_color_buffer_) return false;

    SolidColorConstants constants{{r, g, b, a}};
    constants.opaque = opaque ? 1.0f : 0.0f;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(solid_color_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    context_->Unmap(solid_color_buffer_.Get(), 0);

    ID3D11Buffer* buffers[] = { solid_color_buffer_.Get() };
    context_->PSSetConstantBuffers(2, 1, buffers);
    return true;
}

void Dx11Renderer::DrawSolidQuad(float r, float g, float b, float a) {
    if (!ps_solid_color_ || !SetDrawColor(r, g, b, a)) return;
    context_->OMSetBlendState(overlay_blend_state_.Get(), nullptr, 0xffffffff);
    context_->PSSetShader(ps_solid_color_.Get(), nullptr, 0);
    context_->Draw(4, 0);
    context_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
}

void Dx11Renderer::DrawSolidQuadsInstanced(const SolidInstance* instances, UINT count) {
    if (!context_ || !instances || count == 0 || !vs_solid_instanced_ ||
        !solid_instanced_layout_ || !ps_solid_instanced_) {
        return;
    }
    if (count > solid_instance_capacity_ || !solid_instance_buffer_) {
        UINT new_cap = solid_instance_capacity_ ? solid_instance_capacity_ : 64u;
        while (new_cap < count) new_cap *= 2u;
        D3D11_BUFFER_DESC desc{};
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.ByteWidth = new_cap * static_cast<UINT>(sizeof(SolidInstance));
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Buffer> next_buf;
        if (FAILED(device_->CreateBuffer(&desc, nullptr, next_buf.GetAddressOf()))) {
            return;
        }
        solid_instance_buffer_ = std::move(next_buf);
        solid_instance_capacity_ = new_cap;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(solid_instance_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, instances, static_cast<std::size_t>(count) * sizeof(SolidInstance));
    context_->Unmap(solid_instance_buffer_.Get(), 0);

    ID3D11Buffer* vbs[2] = { vertex_buffer_.Get(), solid_instance_buffer_.Get() };
    UINT strides[2] = { sizeof(Vertex), sizeof(SolidInstance) };
    UINT offsets[2] = { 0, 0 };
    context_->IASetVertexBuffers(0, 2, vbs, strides, offsets);
    context_->IASetInputLayout(solid_instanced_layout_.Get());
    context_->VSSetShader(vs_solid_instanced_.Get(), nullptr, 0);
    context_->PSSetShader(ps_solid_instanced_.Get(), nullptr, 0);
    context_->OMSetBlendState(overlay_blend_state_.Get(), nullptr, 0xffffffff);
    context_->DrawInstanced(4, count, 0, 0);
    context_->OMSetBlendState(nullptr, nullptr, 0xffffffff);

    // Restore base single-quad vertex pipeline state for subsequent video/overlay draws.
    ID3D11Buffer* base_vbs[2] = { vertex_buffer_.Get(), nullptr };
    UINT base_strides[2] = { sizeof(Vertex), 0 };
    UINT base_offsets[2] = { 0, 0 };
    context_->IASetVertexBuffers(0, 2, base_vbs, base_strides, base_offsets);
    context_->IASetInputLayout(input_layout_.Get());
    context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
}

void Dx11Renderer::DrawPremultipliedOverlay(ID3D11ShaderResourceView* srv, const float* modulation) {
    if (!context_ || !srv || !overlay_blend_state_) return;
    SetRotation(VideoRotation::VIDEO_ROTATION_0);
    context_->OMSetBlendState(overlay_blend_state_.Get(), nullptr, 0xffffffff);
    DrawQuad(PixelFormatType::RGBA, &srv, 1, modulation, false);
    context_->OMSetBlendState(nullptr, nullptr, 0xffffffff);
}

bool Dx11Renderer::EndFrame(bool vsync) {
    return EndFrameDirty(vsync, nullptr, 0);
}

bool Dx11Renderer::EndFrameDirty(bool vsync, const RECT* dirty_rects, UINT dirty_count) {
    std::lock_guard<std::mutex> lock(render_mutex_);
    if (!initialized_ || !swap_chain_) return false;
    HRESULT hr = S_OK;
    bool present_called = false;
    std::int64_t present_start_us = SteadyNowUs();
    std::int64_t present_end_us = present_start_us;
#if defined(LIVEKIT_DX11_MODULE_INSPECTION)
    if (before_present_hook_) {
        try { hr = static_cast<HRESULT>(before_present_hook_(present_hook_context_)); }
        catch (...) { hr = E_UNEXPECTED; }
        present_start_us = SteadyNowUs();
        present_end_us = present_start_us;
    }
#endif
    if (SUCCEEDED(hr)) {
        present_start_us = SteadyNowUs();
        if (swap_chain1_ && active_swap_model_ != SwapModel::Discard) {
            DXGI_PRESENT_PARAMETERS params{};
            if (active_swap_model_ == SwapModel::FlipSequential &&
                has_presented_since_resize_ && dirty_rects && dirty_count > 0) {
                params.DirtyRectsCount = dirty_count;
                params.pDirtyRects = const_cast<RECT*>(dirty_rects);
            }
            hr = swap_chain1_->Present1(vsync ? 1 : 0, 0, &params);
            if (hr == DXGI_ERROR_INVALID_CALL && params.DirtyRectsCount > 0) {
                DXGI_PRESENT_PARAMETERS full_params{};
                hr = swap_chain1_->Present1(vsync ? 1 : 0, 0, &full_params);
            }
        } else {
            hr = swap_chain_->Present(vsync ? 1 : 0, 0);
        }
        present_end_us = SteadyNowUs();
        present_called = true;
    }
    last_present_result_ = hr;
    last_present_timing_.present_count = 0;
    last_present_timing_.present_hr = hr;
    last_present_timing_.draw_submit_us =
        (frame_begin_us_ > 0 && present_start_us >= frame_begin_us_)
            ? (present_start_us - frame_begin_us_) : -1;
    last_present_timing_.present_block_us =
        (present_called && SUCCEEDED(hr) && present_end_us >= present_start_us)
            ? (present_end_us - present_start_us) : -1;
    if (present_called && hr == S_OK) {
        has_presented_since_resize_ = true;
        UINT id = 0;
        if (swap_chain_->GetLastPresentCount(&id) == S_OK) {
            last_present_timing_.present_count = id;
        }
    }
    frame_begin_us_ = 0;
    if (FAILED(hr)) {
        // Report the typed failure before cleanup, which may itself block in
        // the driver. The owner retains all COM resources until its teardown.
        initialized_ = false;
        return false;
    }
    return true;
}

bool Dx11Renderer::PollFrameStatistics(HRESULT& out_hr, DXGI_FRAME_STATISTICS& out_stats) const {
    std::lock_guard<std::mutex> lock(render_mutex_);
    if (!initialized_ || !swap_chain_ || !supports_frame_statistics()) {
        return false;
    }
    out_stats = {};
    out_hr = swap_chain_->GetFrameStatistics(&out_stats);
    return true;
}

} // namespace dx11
} // namespace livekit
