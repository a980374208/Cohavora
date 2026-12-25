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

std::uint64_t PackLuid(LUID luid) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(luid.HighPart)) << 32) |
           static_cast<std::uint32_t>(luid.LowPart);
}

LUID UnpackLuid(std::uint64_t packed) noexcept {
    LUID luid{};
    luid.LowPart = static_cast<DWORD>(packed & 0xFFFFFFFFull);
    luid.HighPart = static_cast<LONG>(static_cast<std::uint32_t>(packed >> 32));
    return luid;
}

bool QueryDefaultDxgiAdapterLuid(LUID* out_luid) noexcept {
    if (!out_luid) return false;
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return false;
    }
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (factory->EnumAdapters1(0, &adapter) == DXGI_ERROR_NOT_FOUND || !adapter) {
        return false;
    }
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(adapter->GetDesc1(&desc)) || IsZeroLuid(desc.AdapterLuid)) {
        return false;
    }
    *out_luid = desc.AdapterLuid;
    return true;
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
        if (auto existing = AcquireForAdapter(cached_default)) {
            return existing;
        }
    }

    auto created = CreateDeviceForAdapter(nullptr);
    if (!created) {
        return {};
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = adapters_.begin(); it != adapters_.end();) {
        auto live = it->entry.lock();
        if (!live) {
            it = adapters_.erase(it);
            continue;
        }
        if (SameLuid(it->luid, created->adapter_luid)) {
            if (live->device && SUCCEEDED(live->device->GetDeviceRemovedReason())) {
                ++cache_hits_;
                default_luid_ = it->luid;
                has_default_luid_ = !IsZeroLuid(it->luid);
                cached_default_luid_packed_.store(
                    has_default_luid_ ? PackLuid(it->luid) : 0, std::memory_order_release);
                return live;
            }
            it = adapters_.erase(it);
            continue;
        }
        ++it;
    }
    created->generation = ++generation_;
    ++devices_created_;
    default_luid_ = created->adapter_luid;
    has_default_luid_ = !IsZeroLuid(created->adapter_luid);
    cached_default_luid_packed_.store(
        has_default_luid_ ? PackLuid(created->adapter_luid) : 0, std::memory_order_release);
    adapters_.push_back(AdapterRecord{created->adapter_luid, created});
    return created;
}

std::shared_ptr<SharedD3d11DeviceEntry> SharedD3d11DeviceManager::FindLiveEntryForDevice(
    const ID3D11Device* device) const noexcept {
    if (!device) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& rec : adapters_) {
        auto live = rec.entry.lock();
        if (live && live->device.Get() == device) {
            return live;
        }
    }
    return {};
}

bool SharedD3d11DeviceManager::GetDefaultAdapterLuid(LUID* out_luid) noexcept {
    if (!out_luid) return false;
    const std::uint64_t fast = cached_default_luid_packed_.load(std::memory_order_acquire);
    if (fast != 0) {
        *out_luid = UnpackLuid(fast);
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (has_default_luid_ && !IsZeroLuid(default_luid_)) {
            cached_default_luid_packed_.store(PackLuid(default_luid_), std::memory_order_release);
            *out_luid = default_luid_;
            return true;
        }
    }
    LUID queried{0, 0};
    if (!QueryDefaultDxgiAdapterLuid(&queried) || IsZeroLuid(queried)) {
        return false;
    }
    std::uint64_t expected = 0;
    (void)cached_default_luid_packed_.compare_exchange_strong(
        expected, PackLuid(queried), std::memory_order_acq_rel);
    *out_luid = (expected != 0) ? UnpackLuid(expected) : queried;
    return true;
}

std::shared_ptr<SharedD3d11DeviceEntry> SharedD3d11DeviceManager::AcquireForAdapter(LUID adapter_luid) {
    if (IsZeroLuid(adapter_luid)) {
        return AcquireDefaultDevice();
    }

    bool had_tdr = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = adapters_.begin(); it != adapters_.end();) {
            auto live = it->entry.lock();
            if (!live) {
                it = adapters_.erase(it);
                continue;
            }
            if (!SameLuid(it->luid, adapter_luid)) {
                ++it;
                continue;
            }
            if (live->device) {
                const HRESULT removed = live->device->GetDeviceRemovedReason();
                if (SUCCEEDED(removed)) {
                    ++cache_hits_;
                    return live;
                }
                had_tdr = true;
            }
            adapters_.erase(it);
            break;
        }
    }

    auto retire_missing_or_failed = [&]() -> std::shared_ptr<SharedD3d11DeviceEntry> {
        std::uint64_t new_gen = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto it = adapters_.begin(); it != adapters_.end();) {
                if (it->entry.expired() || SameLuid(it->luid, adapter_luid)) {
                    it = adapters_.erase(it);
                } else {
                    ++it;
                }
            }
            if (has_default_luid_ && SameLuid(default_luid_, adapter_luid)) {
                default_luid_ = LUID{0, 0};
                has_default_luid_ = false;
                cached_default_luid_packed_.store(0, std::memory_order_release);
            }
            if (had_tdr) {
                new_gen = ++generation_;
                ++tdr_resets_;
            }
        }
        if (had_tdr) {
            NotifyListeners(adapter_luid, new_gen);
        }
        return {};
    };

    auto adapter = FindAdapterByLuid(adapter_luid);
    if (!adapter) {
        return retire_missing_or_failed();
    }

    auto created = CreateDeviceForAdapter(adapter.Get());
    if (!created) {
        return retire_missing_or_failed();
    }

    std::uint64_t new_gen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Second health check after reacquiring lock: reuse a healthy entry
        // inserted concurrently instead of replacing it with a duplicate device.
        bool updated = false;
        for (auto it = adapters_.begin(); it != adapters_.end();) {
            auto live = it->entry.lock();
            if (!live) {
                it = adapters_.erase(it);
                continue;
            }
            if (!SameLuid(it->luid, created->adapter_luid)) {
                ++it;
                continue;
            }
            if (live->device &&
                SUCCEEDED(live->device->GetDeviceRemovedReason())) {
                ++cache_hits_;
                return live;
            }
            had_tdr = true;
            new_gen = ++generation_;
            created->generation = new_gen;
            ++devices_created_;
            ++tdr_resets_;
            it->entry = created;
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
            auto live = it->entry.lock();
            if (!live) {
                it = adapters_.erase(it);
                continue;
            }
            const bool match = match_all || SameLuid(it->luid, adapter_luid);
            if (match &&
                (failed_generation == 0 || live->generation <= failed_generation)) {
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
                cached_default_luid_packed_.store(0, std::memory_order_release);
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

std::uint64_t SharedD3d11DeviceManager::ReportDeviceRemoved(
    const ID3D11Device* failed_device,
    std::uint64_t failed_generation) {
    if (!failed_device) return 0;
    LUID retired_luid{0, 0};
    std::uint64_t new_gen = 0;
    bool retired = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = adapters_.begin(); it != adapters_.end();) {
            auto live = it->entry.lock();
            if (!live) {
                it = adapters_.erase(it);
                continue;
            }
            if (live->device.Get() == failed_device &&
                (failed_generation == 0 || live->generation <= failed_generation)) {
                retired_luid = it->luid;
                it = adapters_.erase(it);
                retired = true;
                break;
            }
            ++it;
        }
        if (retired) {
            if (has_default_luid_ && SameLuid(default_luid_, retired_luid)) {
                default_luid_ = LUID{0, 0};
                has_default_luid_ = false;
                cached_default_luid_packed_.store(0, std::memory_order_release);
            }
            new_gen = ++generation_;
            ++tdr_resets_;
        } else {
            new_gen = generation_;
        }
    }
    if (retired) {
        NotifyListeners(retired_luid, new_gen);
        return new_gen;
    }
    LUID queried_luid{0, 0};
    if (QueryDeviceAdapterLuid(const_cast<ID3D11Device*>(failed_device), &queried_luid) &&
        !IsZeroLuid(queried_luid)) {
        return ReportDeviceRemoved(queried_luid, failed_generation);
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
    std::size_t live_count = 0;
    for (const auto& rec : adapters_) {
        if (!rec.entry.expired()) {
            ++live_count;
        }
    }
    return SharedD3d11Diagnostics{
        devices_created_,
        cache_hits_,
        tdr_resets_,
        live_count,
    };
}

void SharedD3d11DeviceManager::ClearAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    adapters_.clear();
    default_luid_ = LUID{0, 0};
    has_default_luid_ = false;
    cached_default_luid_packed_.store(0, std::memory_order_release);
}

} // namespace livekit::win
