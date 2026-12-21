// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "platform/win/shared_d3d11_device_manager.h"

#include <algorithm>
#include <dxgi1_2.h>
#include <utility>

namespace livekit::win {
namespace {

bool SameLuid(LUID a, LUID b) noexcept {
    return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
}

bool IsZeroLuid(LUID luid) noexcept {
    return luid.LowPart == 0 && luid.HighPart == 0;
}

bool QueryDeviceAdapterLuid(ID3D11Device* device, LUID* out_luid) noexcept {
    if (!device || !out_luid) return false;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi_device))) || !dxgi_device) {
        return false;
    }
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgi_device->GetAdapter(&adapter)) || !adapter) {
        return false;
    }
    DXGI_ADAPTER_DESC desc{};
    if (FAILED(adapter->GetDesc(&desc))) {
        return false;
    }
    *out_luid = desc.AdapterLuid;
    return true;
}

Microsoft::WRL::ComPtr<IDXGIAdapter1> FindAdapterByLuid(LUID target_luid) noexcept {
    if (IsZeroLuid(target_luid)) return {};
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return {};
    }
    for (UINT idx = 0;; ++idx) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(idx, &adapter) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (!adapter) continue;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && SameLuid(desc.AdapterLuid, target_luid)) {
            return adapter;
        }
    }
    return {};
}

} // namespace

SharedD3d11DeviceManager& SharedD3d11DeviceManager::Instance() {
    static auto* const inst = new SharedD3d11DeviceManager();
    return *inst;
}

std::shared_ptr<SharedD3d11DeviceEntry> SharedD3d11DeviceManager::CreateDeviceForAdapter(
    IDXGIAdapter1* adapter) {
    static constexpr D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
    };
    const D3D_DRIVER_TYPE driver_type = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL selected = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDevice(
        adapter,
        driver_type,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
        kLevels,
        static_cast<UINT>(std::size(kLevels)),
        D3D11_SDK_VERSION,
        &device,
        &selected,
        &context);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            adapter,
            driver_type,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            kLevels,
            static_cast<UINT>(std::size(kLevels)),
            D3D11_SDK_VERSION,
            &device,
            &selected,
            &context);
    }
    if (FAILED(hr) || !device || !context) {
        return {};
    }

    Microsoft::WRL::ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(device.As(&multithread)) && multithread) {
        multithread->SetMultithreadProtected(TRUE);
    }

    auto entry = std::make_shared<SharedD3d11DeviceEntry>();
    entry->device = device;
    entry->context = context;
    (void)device.As(&entry->device5);
    (void)context.As(&entry->context4);
    if (!QueryDeviceAdapterLuid(device.Get(), &entry->adapter_luid)) {
        entry->adapter_luid = LUID{0, 0};
    }
    entry->context_mutex = std::make_shared<std::mutex>();
    return entry;
}

std::shared_ptr<SharedD3d11DeviceEntry> SharedD3d11DeviceManager::AcquireDefaultDevice() {
    LUID cached_default{0, 0};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (has_default_luid_) {
            cached_default = default_luid_;
        }
    }
    if (!IsZeroLuid(cached_default)) {
        return AcquireForAdapter(cached_default);
    }

    auto created = CreateDeviceForAdapter(nullptr);
    if (!created) {
        return {};
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& rec : adapters_) {
        if (SameLuid(rec.luid, created->adapter_luid) && rec.entry &&
            rec.entry->device && SUCCEEDED(rec.entry->device->GetDeviceRemovedReason())) {
            ++cache_hits_;
            default_luid_ = rec.luid;
            has_default_luid_ = true;
            return rec.entry;
        }
    }
    created->generation = ++generation_;
    ++devices_created_;
    default_luid_ = created->adapter_luid;
    has_default_luid_ = !IsZeroLuid(created->adapter_luid);
    adapters_.push_back(AdapterRecord{created->adapter_luid, created});
    return created;
}

std::shared_ptr<SharedD3d11DeviceEntry> SharedD3d11DeviceManager::AcquireForAdapter(LUID adapter_luid) {
    if (IsZeroLuid(adapter_luid)) {
        return AcquireDefaultDevice();
    }

    bool had_tdr = false;
    std::uint64_t failed_gen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = adapters_.begin(); it != adapters_.end(); ++it) {
            if (!SameLuid(it->luid, adapter_luid)) continue;
            if (it->entry && it->entry->device) {
                const HRESULT removed = it->entry->device->GetDeviceRemovedReason();
                if (SUCCEEDED(removed)) {
                    ++cache_hits_;
                    return it->entry;
                }
                had_tdr = true;
                failed_gen = it->entry->generation;
            }
            adapters_.erase(it);
            break;
        }
    }

    auto adapter = FindAdapterByLuid(adapter_luid);
    auto created = CreateDeviceForAdapter(adapter.Get());
    if (!created) {
        if (had_tdr) {
            ReportDeviceRemoved(adapter_luid, failed_gen);
        }
        return {};
    }

    std::uint64_t new_gen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Second health check after reacquiring lock: reuse a healthy entry
        // inserted concurrently instead of replacing it with a duplicate device.
        bool updated = false;
        for (auto& rec : adapters_) {
            if (!SameLuid(rec.luid, created->adapter_luid)) continue;
            if (rec.entry && rec.entry->device &&
                SUCCEEDED(rec.entry->device->GetDeviceRemovedReason())) {
                ++cache_hits_;
                return rec.entry;
            }
            if (rec.entry && !had_tdr) {
                had_tdr = true;
                failed_gen = rec.entry->generation;
            }
            new_gen = ++generation_;
            created->generation = new_gen;
            ++devices_created_;
            if (had_tdr) {
                ++tdr_resets_;
            }
            rec.entry = created;
            updated = true;
            break;
        }
        if (!updated) {
            new_gen = ++generation_;
            created->generation = new_gen;
            ++devices_created_;
            if (had_tdr) {
                ++tdr_resets_;
            }
            adapters_.push_back(AdapterRecord{created->adapter_luid, created});
        }
    }
    if (had_tdr) {
        NotifyListeners(created->adapter_luid, new_gen);
    }
    return created;
}

std::uint64_t SharedD3d11DeviceManager::ReportDeviceRemoved(
    LUID adapter_luid,
    std::uint64_t failed_generation) {
    std::uint64_t new_gen = 0;
    bool retired = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool match_all = IsZeroLuid(adapter_luid);
        for (auto it = adapters_.begin(); it != adapters_.end();) {
            const bool match = match_all || SameLuid(it->luid, adapter_luid);
            if (match && it->entry &&
                (failed_generation == 0 || it->entry->generation <= failed_generation)) {
                it = adapters_.erase(it);
                retired = true;
                if (!match_all) {
                    break;
                }
                continue;
            }
            ++it;
        }
        if (retired) {
            if (match_all || (has_default_luid_ && SameLuid(default_luid_, adapter_luid))) {
                default_luid_ = LUID{0, 0};
                has_default_luid_ = false;
            }
            new_gen = ++generation_;
            ++tdr_resets_;
        } else {
            new_gen = generation_;
        }
    }
    if (retired) {
        NotifyListeners(adapter_luid, new_gen);
    }
    return new_gen;
}

std::uint64_t SharedD3d11DeviceManager::RegisterResetListener(ResetListener listener) {
    if (!listener) return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t id = next_listener_id_++;
    listeners_.push_back(ListenerSlot{id, std::move(listener)});
    return id;
}

void SharedD3d11DeviceManager::UnregisterResetListener(std::uint64_t listener_id) {
    if (listener_id == 0) return;
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(
        std::remove_if(listeners_.begin(), listeners_.end(),
                       [listener_id](const ListenerSlot& s) { return s.id == listener_id; }),
        listeners_.end());
}

void SharedD3d11DeviceManager::NotifyListeners(LUID adapter_luid, std::uint64_t new_generation) {
    std::vector<ResetListener> snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot.reserve(listeners_.size());
        for (const auto& s : listeners_) {
            if (s.fn) snapshot.push_back(s.fn);
        }
    }
    for (const auto& fn : snapshot) {
        try {
            fn(adapter_luid, new_generation);
        } catch (...) {
        }
    }
}

SharedD3d11Diagnostics SharedD3d11DeviceManager::GetDiagnostics() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return SharedD3d11Diagnostics{
        devices_created_,
        cache_hits_,
        tdr_resets_,
        adapters_.size(),
    };
}

void SharedD3d11DeviceManager::ClearAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    adapters_.clear();
    default_luid_ = LUID{0, 0};
    has_default_luid_ = false;
}

} // namespace livekit::win
