// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/perf_platform.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include "platform/win/shared_d3d11_device_manager.h"

#if defined(COHAVORA_HAS_PERF_GPU_BENCH_SHADER)
#include "perf_gpu_bench_shaders_bc.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace livekit::telemetry::detail {
namespace {

using Clock = std::chrono::steady_clock;

// Matches Windows SDK PROCESSOR_POWER_INFORMATION layout (winnt.h/powrprof.h).
struct LocalProcessorPowerInfo {
    ULONG Number;
    ULONG MaxMhz;
    ULONG CurrentMhz;
    ULONG MhzLimit;
    ULONG MaxIdleState;
    ULONG CurrentIdleState;
};

using CallNtPowerInformationFn = LONG(WINAPI*)(
    int InformationLevel,
    PVOID InputBuffer,
    ULONG InputBufferLength,
    PVOID OutputBuffer,
    ULONG OutputBufferLength);

using GetSystemCpuSetInfoFn = BOOL(WINAPI*)(
    PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);

using SetThreadSelectedCpuSetsFn = BOOL(WINAPI*)(
    HANDLE Thread, const ULONG* CpuSetIds, ULONG CpuSetIdCount);

using D3D11CreateDeviceFn = HRESULT(WINAPI*)(
    IDXGIAdapter* pAdapter,
    D3D_DRIVER_TYPE DriverType,
    HMODULE Software,
    UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels,
    UINT FeatureLevels,
    UINT SDKVersion,
    ID3D11Device** ppDevice,
    D3D_FEATURE_LEVEL* pFeatureLevel,
    ID3D11DeviceContext** ppImmediateContext);

using CreateDxgiFactory1Fn = HRESULT(WINAPI*)(REFIID riid, void** ppFactory);

struct ScopedModule final {
    HMODULE handle = nullptr;
    explicit ScopedModule(const wchar_t* name) noexcept : handle(::LoadLibraryW(name)) {}
    ~ScopedModule() noexcept {
        if (handle) {
            ::FreeLibrary(handle);
        }
    }
    ScopedModule(const ScopedModule&) = delete;
    ScopedModule& operator=(const ScopedModule&) = delete;
};

std::string WideAsciiToString(const wchar_t* src, std::size_t max_chars) {
    std::string out;
    out.reserve(std::min<std::size_t>(max_chars, 128));
    for (std::size_t i = 0; i < max_chars; ++i) {
        const wchar_t ch = src[i];
        if (ch == L'\0') break;
        if (ch >= 0x20 && ch <= 0x7e) {
            out.push_back(static_cast<char>(ch));
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

bool SameLuid(LUID a, LUID b) noexcept {
    return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
}

bool IsZeroLuid(LUID luid) noexcept {
    return luid.LowPart == 0 && luid.HighPart == 0;
}

bool WaitForGpuDisjointTimestamps(
    ID3D11DeviceContext* context,
    ID3D11Query* q_dj,
    ID3D11Query* q_begin,
    ID3D11Query* q_end,
    double& out_elapsed_s) noexcept {
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj_data{};
    UINT64 ts_begin = 0;
    UINT64 ts_end = 0;
    const auto wait_deadline = Clock::now() + std::chrono::milliseconds(2000);
    bool got_dj = false;
    bool got_b = false;
    bool got_e = false;
    while (Clock::now() < wait_deadline && (!got_dj || !got_b || !got_e)) {
        if (!got_dj && context->GetData(q_dj, &dj_data, sizeof(dj_data), 0) == S_OK) {
            got_dj = true;
        }
        if (!got_b && context->GetData(q_begin, &ts_begin, sizeof(ts_begin), 0) == S_OK) {
            got_b = true;
        }
        if (!got_e && context->GetData(q_end, &ts_end, sizeof(ts_end), 0) == S_OK) {
            got_e = true;
        }
        if (!got_dj || !got_b || !got_e) {
            std::this_thread::yield();
        }
    }
    if (!got_dj || !got_b || !got_e || dj_data.Disjoint || dj_data.Frequency == 0 || ts_end <= ts_begin) {
        return false;
    }
    out_elapsed_s = static_cast<double>(ts_end - ts_begin) / static_cast<double>(dj_data.Frequency);
    return std::isfinite(out_elapsed_s) && out_elapsed_s > 1e-6;
}

} // namespace

ScopedPerfCorePreference::ScopedPerfCorePreference() noexcept {
    HMODULE kernel32 = ::GetModuleHandleW(L"kernel32.dll");
    if (!kernel32) return;
    auto get_cpu_sets = reinterpret_cast<GetSystemCpuSetInfoFn>(
        ::GetProcAddress(kernel32, "GetSystemCpuSetInformation"));
    auto set_thread_cpu_sets = reinterpret_cast<SetThreadSelectedCpuSetsFn>(
        ::GetProcAddress(kernel32, "SetThreadSelectedCpuSets"));
    if (!get_cpu_sets || !set_thread_cpu_sets) return;

    ULONG required = 0;
    get_cpu_sets(nullptr, 0, &required, ::GetCurrentProcess(), 0);
    if (required == 0 || required > 1024 * 1024) return;

    std::vector<std::uint8_t> buffer(required);
    if (get_cpu_sets(
            reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()),
            required, &required, ::GetCurrentProcess(), 0) == FALSE) {
        return;
    }

    std::uint8_t min_eff = 255;
    std::uint8_t max_eff = 0;
    struct SetEntry {
        ULONG id;
        std::uint8_t eff;
    };
    std::vector<SetEntry> entries;
    std::size_t offset = 0;
    while (offset + sizeof(SYSTEM_CPU_SET_INFORMATION) <= required) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Size == 0 || offset + info->Size > required) break;
        if (info->Type == CpuSetInformation) {
            min_eff = (std::min)(min_eff, info->CpuSet.EfficiencyClass);
            max_eff = (std::max)(max_eff, info->CpuSet.EfficiencyClass);
            entries.push_back({info->CpuSet.Id, info->CpuSet.EfficiencyClass});
        }
        offset += info->Size;
    }
    if (entries.empty() || max_eff <= min_eff) return;

    std::vector<ULONG> p_ids;
    p_ids.reserve(entries.size());
    for (const auto& entry : entries) {
        if (entry.eff == max_eff) {
            p_ids.push_back(entry.id);
        }
    }
    if (p_ids.empty()) return;

    if (set_thread_cpu_sets(::GetCurrentThread(), p_ids.data(), static_cast<ULONG>(p_ids.size())) != FALSE) {
        active_ = true;
    }
}

ScopedPerfCorePreference::~ScopedPerfCorePreference() noexcept {
    if (!active_) return;
    HMODULE kernel32 = ::GetModuleHandleW(L"kernel32.dll");
    if (!kernel32) return;
    auto set_thread_cpu_sets = reinterpret_cast<SetThreadSelectedCpuSetsFn>(
        ::GetProcAddress(kernel32, "SetThreadSelectedCpuSets"));
    if (set_thread_cpu_sets) {
        set_thread_cpu_sets(::GetCurrentThread(), nullptr, 0);
    }
    active_ = false;
}

HostSystemIdentity PlatformQueryHostIdentity() noexcept {
    HostSystemIdentity out;
    std::array<wchar_t, 256> model{};
    DWORD bytes = static_cast<DWORD>(sizeof(model));
    if (::RegGetValueW(
            HKEY_LOCAL_MACHINE,
            L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
            L"ProcessorNameString",
            RRF_RT_REG_SZ | RRF_ZEROONFAILURE,
            nullptr, model.data(), &bytes) == ERROR_SUCCESS) {
        std::string parsed = WideAsciiToString(model.data(), model.size());
        if (!parsed.empty()) {
            out.cpu_model = std::move(parsed);
        }
    }

    DWORD nominal_mhz = 0;
    DWORD mhz_bytes = sizeof(nominal_mhz);
    if (::RegGetValueW(
            HKEY_LOCAL_MACHINE,
            L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
            L"~MHz",
            RRF_RT_REG_DWORD | RRF_ZEROONFAILURE,
            nullptr, &nominal_mhz, &mhz_bytes) == ERROR_SUCCESS &&
        nominal_mhz > 0) {
        out.cpu_nominal_mhz = static_cast<double>(nominal_mhz);
    }

    SYSTEM_POWER_STATUS sps{};
    if (::GetSystemPowerStatus(&sps) != FALSE) {
        if (sps.ACLineStatus == 1) out.ac_power_status = "AC";
        else if (sps.ACLineStatus == 0) out.ac_power_status = "BATTERY";
    }
    return out;
}

CpuFrequencySample PlatformQueryCpuFrequency() noexcept {
    CpuFrequencySample out;
    ScopedModule powrprof(L"PowrProf.dll");
    if (!powrprof.handle) return out;
    auto call_nt_power = reinterpret_cast<CallNtPowerInformationFn>(
        ::GetProcAddress(powrprof.handle, "CallNtPowerInformation"));
    if (!call_nt_power) return out;

    const DWORD logical = ::GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (logical == 0 || logical > 1024) return out;

    std::vector<LocalProcessorPowerInfo> infos(logical);
    constexpr int kProcessorInformation = 11; // POWER_INFORMATION_LEVEL::ProcessorInformation
    const LONG status = call_nt_power(
        kProcessorInformation,
        nullptr,
        0,
        infos.data(),
        static_cast<ULONG>(infos.size() * sizeof(LocalProcessorPowerInfo)));
    if (status != 0) return out; // STATUS_SUCCESS == 0

    double sum_cur = 0.0;
    double sum_max = 0.0;
    std::uint32_t valid_count = 0;
    for (const auto& info : infos) {
        if (info.MaxMhz > 0 && info.CurrentMhz > 0) {
            sum_cur += static_cast<double>(info.CurrentMhz);
            sum_max += static_cast<double>(info.MaxMhz);
            ++valid_count;
        }
    }
    if (valid_count == 0 || sum_max <= 0.0) return out;

    out.current_mhz = sum_cur / static_cast<double>(valid_count);
    out.max_mhz = sum_max / static_cast<double>(valid_count);
    out.freq_ratio = std::clamp(out.current_mhz / out.max_mhz, 0.1, 2.5);
    out.valid = std::isfinite(out.freq_ratio);
    return out;
}

GpuBenchResult PlatformRunDefaultGpuBench() noexcept {
    GpuBenchResult out;
    ScopedModule d3d11_mod(L"d3d11.dll");
    if (!d3d11_mod.handle) return out;
    auto create_device = reinterpret_cast<D3D11CreateDeviceFn>(
        ::GetProcAddress(d3d11_mod.handle, "D3D11CreateDevice"));
    if (!create_device) return out;

    {
        using Microsoft::WRL::ComPtr;
        D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        const HRESULT hr = create_device(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            0,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            &device,
            &fl,
            &context);
        if (FAILED(hr) || !device || !context) {
            return out;
        }

        ComPtr<IDXGIDevice> dxgi_device;
        ComPtr<IDXGIAdapter> adapter;
        if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(&adapter))) {
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(adapter->GetDesc(&desc))) {
                std::string name = WideAsciiToString(desc.Description, std::size(desc.Description));
                if (!name.empty()) out.gpu_model = std::move(name);
                out.vendor_id = static_cast<std::uint32_t>(desc.VendorId);
                out.device_id = static_cast<std::uint32_t>(desc.DeviceId);
                out.dedicated_vram_mib = static_cast<std::uint64_t>(desc.DedicatedVideoMemory) / (1024ULL * 1024ULL);
            }
        }
        out.backend = "dx11-headless";

        constexpr UINT kW = 1920;
        constexpr UINT kH = 1080;
        constexpr int kCopyFrames = 60;
        D3D11_TEXTURE2D_DESC tex_desc{};
        tex_desc.Width = kW;
        tex_desc.Height = kH;
        tex_desc.MipLevels = 1;
        tex_desc.ArraySize = 1;
        tex_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        tex_desc.SampleDesc.Count = 1;
        tex_desc.Usage = D3D11_USAGE_DEFAULT;
        tex_desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        ComPtr<ID3D11Texture2D> src_tex, dst_tex;
        ComPtr<ID3D11RenderTargetView> rtv;
        if (FAILED(device->CreateTexture2D(&tex_desc, nullptr, &src_tex)) ||
            FAILED(device->CreateTexture2D(&tex_desc, nullptr, &dst_tex)) ||
            FAILED(device->CreateRenderTargetView(dst_tex.Get(), nullptr, &rtv))) {
            return out;
        }

        D3D11_QUERY_DESC dj_desc{};
        dj_desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        D3D11_QUERY_DESC ts_desc{};
        ts_desc.Query = D3D11_QUERY_TIMESTAMP;
        ComPtr<ID3D11Query> q_dj, q_begin, q_end;
        if (FAILED(device->CreateQuery(&dj_desc, &q_dj)) ||
            FAILED(device->CreateQuery(&ts_desc, &q_begin)) ||
            FAILED(device->CreateQuery(&ts_desc, &q_end))) {
            return out;
        }

        // Pass 1 (v1-compatible): VRAM clear + copy bandwidth.
        const float clear_color[4] = {0.1f, 0.2f, 0.3f, 1.0f};
        for (int i = 0; i < 6; ++i) {
            context->ClearRenderTargetView(rtv.Get(), clear_color);
            context->CopyResource(src_tex.Get(), dst_tex.Get());
            context->CopyResource(dst_tex.Get(), src_tex.Get());
        }

        context->Begin(q_dj.Get());
        context->End(q_begin.Get());
        for (int i = 0; i < kCopyFrames; ++i) {
            const float tint[4] = {static_cast<float>(i % 10) * 0.1f, 0.25f, 0.5f, 1.0f};
            context->ClearRenderTargetView(rtv.Get(), tint);
            context->CopyResource(src_tex.Get(), dst_tex.Get());
            context->CopyResource(dst_tex.Get(), src_tex.Get());
        }
        context->End(q_end.Get());
        context->End(q_dj.Get());
        context->Flush();

        double copy_elapsed_s = 0.0;
        if (WaitForGpuDisjointTimestamps(context.Get(), q_dj.Get(), q_begin.Get(), q_end.Get(), copy_elapsed_s)) {
            const double total_mpix =
                (static_cast<double>(kW) * static_cast<double>(kH) / 1e6) * static_cast<double>(kCopyFrames);
            out.supported = true;
            out.render_mpix_per_sec = total_mpix / copy_elapsed_s;
        }

#if defined(COHAVORA_HAS_PERF_GPU_BENCH_SHADER)
        // Pass 2 (v2): Precompiled HLSL ALU (1792 FLOPs/px = 64 * (3*8 + 4)) + 4x bilinear texture sampling.
        std::vector<std::uint32_t> seed_pixels(static_cast<std::size_t>(kW) * kH);
        for (UINT y = 0; y < kH; ++y) {
            for (UINT x = 0; x < kW; ++x) {
                const std::uint32_t r = (x * 7u + y * 3u) & 0xffu;
                const std::uint32_t g = (x * 5u + y * 11u) & 0xffu;
                const std::uint32_t b = (x * 13u + y * 2u) & 0xffu;
                seed_pixels[static_cast<std::size_t>(y) * kW + x] = 0xff000000u | (b << 16) | (g << 8) | r;
            }
        }
        D3D11_SUBRESOURCE_DATA init_data{};
        init_data.pSysMem = seed_pixels.data();
        init_data.SysMemPitch = kW * sizeof(std::uint32_t);

        D3D11_TEXTURE2D_DESC srv_tex_desc = tex_desc;
        srv_tex_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        srv_tex_desc.Usage = D3D11_USAGE_IMMUTABLE;

        ComPtr<ID3D11Texture2D> input_tex;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11VertexShader> vs;
        ComPtr<ID3D11PixelShader> ps;
        ComPtr<ID3D11SamplerState> sampler;
        ComPtr<ID3D11Buffer> cbuffer;
        ComPtr<ID3D11Query> sq_dj, sq_begin, sq_end;

        D3D11_SAMPLER_DESC samp_desc{};
        samp_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samp_desc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        samp_desc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        samp_desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        samp_desc.MaxLOD = D3D11_FLOAT32_MAX;

        struct BenchParamsData {
            float frame_seed;
            float inv_w;
            float inv_h;
            float gain;
        };
        static_assert(sizeof(BenchParamsData) == 16);

        D3D11_BUFFER_DESC cb_desc{};
        cb_desc.ByteWidth = sizeof(BenchParamsData);
        cb_desc.Usage = D3D11_USAGE_DYNAMIC;
        cb_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cb_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        if (SUCCEEDED(device->CreateTexture2D(&srv_tex_desc, &init_data, &input_tex)) &&
            SUCCEEDED(device->CreateShaderResourceView(input_tex.Get(), nullptr, &srv)) &&
            SUCCEEDED(device->CreateVertexShader(kPerfBenchBc_VS, sizeof(kPerfBenchBc_VS), nullptr, &vs)) &&
            SUCCEEDED(device->CreatePixelShader(kPerfBenchBc_PS, sizeof(kPerfBenchBc_PS), nullptr, &ps)) &&
            SUCCEEDED(device->CreateSamplerState(&samp_desc, &sampler)) &&
            SUCCEEDED(device->CreateBuffer(&cb_desc, nullptr, &cbuffer)) &&
            SUCCEEDED(device->CreateQuery(&dj_desc, &sq_dj)) &&
            SUCCEEDED(device->CreateQuery(&ts_desc, &sq_begin)) &&
            SUCCEEDED(device->CreateQuery(&ts_desc, &sq_end))) {
            D3D11_VIEWPORT vp{};
            vp.Width = static_cast<float>(kW);
            vp.Height = static_cast<float>(kH);
            vp.MaxDepth = 1.0f;

            context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
            context->RSSetViewports(1, &vp);
            context->IASetInputLayout(nullptr);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs.Get(), nullptr, 0);
            context->PSSetShader(ps.Get(), nullptr, 0);
            context->PSSetConstantBuffers(0, 1, cbuffer.GetAddressOf());
            context->PSSetShaderResources(0, 1, srv.GetAddressOf());
            context->PSSetSamplers(0, 1, sampler.GetAddressOf());

            auto update_cb = [&](int frame_idx) {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(context->Map(cbuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* p = static_cast<BenchParamsData*>(mapped.pData);
                    p->frame_seed = 0.1f + static_cast<float>(frame_idx) * 0.037f;
                    p->inv_w = 1.0f / static_cast<float>(kW);
                    p->inv_h = 1.0f / static_cast<float>(kH);
                    p->gain = 1.0f + static_cast<float>(frame_idx % 7) * 0.05f;
                    context->Unmap(cbuffer.Get(), 0);
                }
            };

            // Warm up GPU out of idle P-state before timing.
            for (int i = 0; i < 4; ++i) {
                update_cb(i);
                context->Draw(3, 0);
            }
            context->Flush();

            constexpr int kShaderFrames = 40;
            context->Begin(sq_dj.Get());
            context->End(sq_begin.Get());
            for (int i = 0; i < kShaderFrames; ++i) {
                update_cb(10 + i);
                context->Draw(3, 0);
            }
            context->End(sq_end.Get());
            context->End(sq_dj.Get());
            context->Flush();

            double shader_elapsed_s = 0.0;
            if (WaitForGpuDisjointTimestamps(
                    context.Get(), sq_dj.Get(), sq_begin.Get(), sq_end.Get(), shader_elapsed_s)) {
                constexpr double kShaderFlopsPerPixel = 64.0 * (3.0 * 8.0 + 4.0); // 1792.0 FLOPs/px
                const double total_pixels =
                    static_cast<double>(kW) * static_cast<double>(kH) * static_cast<double>(kShaderFrames);
                out.shader_bench_supported = true;
                out.shader_gflops = (total_pixels * kShaderFlopsPerPixel / 1e9) / shader_elapsed_s;
                out.tex_gpix_per_sec = (total_pixels * 4.0 / 1e9) / shader_elapsed_s;
                out.supported = true;
                out.backend = "dx11-headless-shader-v2";
            }

            // Unbind SRV/RTV/CB cleanly before releasing local ComPtrs.
            ID3D11ShaderResourceView* null_srv = nullptr;
            ID3D11RenderTargetView* null_rtv = nullptr;
            context->PSSetShaderResources(0, 1, &null_srv);
            context->OMSetRenderTargets(1, &null_rtv, nullptr);
        }
#endif
    }
    return out;
}

struct PlatformProcessVramSampler::Impl {
    struct HardwareAdapterEntry {
        Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter3;
        LUID luid{0, 0};
    };

    HMODULE dxgi_module = nullptr;
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> preferred_adapter3;
    LUID preferred_luid{0, 0};
    bool matched_active_luid = false;
    std::vector<HardwareAdapterEntry> hardware_adapters;
    bool init_attempted = false;
    std::string init_error;

    void Reset() noexcept {
        preferred_adapter3.Reset();
        preferred_luid = LUID{0, 0};
        matched_active_luid = false;
        std::vector<HardwareAdapterEntry>{}.swap(hardware_adapters);
        factory.Reset();
        if (dxgi_module) {
            ::FreeLibrary(dxgi_module);
            dxgi_module = nullptr;
        }
        init_attempted = false;
        init_error.clear();
    }

    bool BindAdapters(bool has_target_luid, LUID target_luid) noexcept {
        preferred_adapter3.Reset();
        preferred_luid = LUID{0, 0};
        matched_active_luid = false;
        std::vector<HardwareAdapterEntry>{}.swap(hardware_adapters);
        if (!factory) {
            return false;
        }

        std::vector<HardwareAdapterEntry> candidates;
        candidates.reserve(4);
        for (UINT idx = 0; idx < 32; ++idx) {
            Microsoft::WRL::ComPtr<IDXGIAdapter1> candidate;
            const HRESULT hr = factory->EnumAdapters1(idx, &candidate);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(hr) || !candidate) continue;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(candidate->GetDesc1(&desc))) continue;
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter3;
            if (FAILED(candidate.As(&adapter3)) || !adapter3) continue;

            if (has_target_luid && SameLuid(desc.AdapterLuid, target_luid)) {
                preferred_adapter3 = std::move(adapter3);
                preferred_luid = desc.AdapterLuid;
                matched_active_luid = true;
                // Avoid retaining or periodically polling sleeping discrete GPUs
                // once the active rendering adapter LUID is matched.
                return true;
            }
            candidates.push_back(HardwareAdapterEntry{std::move(adapter3), desc.AdapterLuid});
        }

        if (candidates.empty()) {
            return false;
        }
        hardware_adapters = std::move(candidates);
        return true;
    }

    bool EnsureInitialized() noexcept {
        if (preferred_adapter3 || !hardware_adapters.empty()) {
            LUID active_luid{0, 0};
            const bool has_active_luid =
                livekit::win::SharedD3d11DeviceManager::Instance().GetDefaultAdapterLuid(&active_luid) &&
                !IsZeroLuid(active_luid);
            if (has_active_luid && (!matched_active_luid || !SameLuid(preferred_luid, active_luid))) {
                (void)BindAdapters(true, active_luid);
            }
            return preferred_adapter3 || !hardware_adapters.empty();
        }
        if (init_attempted) return false;
        init_attempted = true;

        dxgi_module = ::LoadLibraryW(L"dxgi.dll");
        if (!dxgi_module) {
            init_error = "dxgi_dll_load_failed";
            return false;
        }
        auto create_factory = reinterpret_cast<CreateDxgiFactory1Fn>(
            ::GetProcAddress(dxgi_module, "CreateDXGIFactory1"));
        if (!create_factory || FAILED(create_factory(IID_PPV_ARGS(&factory))) || !factory) {
            Reset();
            init_attempted = true;
            init_error = "dxgi_factory_create_failed";
            return false;
        }

        LUID active_luid{0, 0};
        const bool has_active_luid =
            livekit::win::SharedD3d11DeviceManager::Instance().GetDefaultAdapterLuid(&active_luid) &&
            !IsZeroLuid(active_luid);
        if (!BindAdapters(has_active_luid, active_luid)) {
            Reset();
            init_attempted = true;
            init_error = "dxgi_adapter3_unavailable";
            return false;
        }
        return true;
    }
};

PlatformProcessVramSampler::PlatformProcessVramSampler() noexcept = default;

PlatformProcessVramSampler::~PlatformProcessVramSampler() noexcept {
    Reset();
    delete impl_;
    impl_ = nullptr;
}

ProcessVramSample PlatformProcessVramSampler::Sample() noexcept {
    ProcessVramSample out;
    out.supported = true;
    if (!impl_) {
        impl_ = new (std::nothrow) Impl();
        if (!impl_) {
            out.reason = "vram_sampler_alloc_failed";
            return out;
        }
    }
    if (!impl_->EnsureInitialized()) {
        out.supported = false;
        out.reason = impl_->init_error.empty() ? "dxgi_adapter3_unavailable" : impl_->init_error;
        return out;
    }

    if (impl_->matched_active_luid && impl_->preferred_adapter3) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        const HRESULT hr = impl_->preferred_adapter3->QueryVideoMemoryInfo(
            0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
        if (FAILED(hr)) {
            impl_->Reset();
            out.valid = false;
            out.reason = "dxgi_query_video_memory_failed";
            return out;
        }
        out.valid = true;
        out.current_bytes = static_cast<std::uint64_t>(info.CurrentUsage);
        out.budget_bytes = static_cast<std::uint64_t>(info.Budget);
        out.reason = "dxgi_local_vram_valid";
        return out;
    }

    bool any_succeeded = false;
    bool has_active_usage = false;
    std::uint64_t active_usage_sum = 0;
    std::uint64_t active_budget_sum = 0;
    std::uint64_t fallback_budget = 0;
    for (const auto& entry : impl_->hardware_adapters) {
        if (!entry.adapter3) continue;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        const HRESULT hr = entry.adapter3->QueryVideoMemoryInfo(
            0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
        if (FAILED(hr)) continue;
        if (!any_succeeded) {
            fallback_budget = static_cast<std::uint64_t>(info.Budget);
            any_succeeded = true;
        }
        if (info.CurrentUsage > 0) {
            has_active_usage = true;
            active_usage_sum += static_cast<std::uint64_t>(info.CurrentUsage);
            active_budget_sum += static_cast<std::uint64_t>(info.Budget);
        }
    }
    if (!any_succeeded) {
        impl_->Reset();
        out.valid = false;
        out.reason = "dxgi_query_video_memory_failed";
        return out;
    }
    out.valid = true;
    out.current_bytes = has_active_usage ? active_usage_sum : 0;
    out.budget_bytes = has_active_usage ? active_budget_sum : fallback_budget;
    out.reason = "dxgi_local_vram_valid";
    return out;
}

void PlatformProcessVramSampler::Reset() noexcept {
    if (impl_) {
        impl_->Reset();
    }
}

} // namespace livekit::telemetry::detail

#endif
