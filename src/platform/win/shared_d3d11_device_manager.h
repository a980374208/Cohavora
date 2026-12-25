// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include <d3d11.h>
#include <d3d11_4.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace livekit::win {

struct SharedD3d11DeviceEntry {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11Device5> device5;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext4> context4;
    LUID adapter_luid{0, 0};
    std::uint64_t generation = 0;
    std::shared_ptr<std::mutex> context_mutex;
};

struct SharedD3d11Diagnostics {
    std::uint64_t devices_created = 0;
    std::uint64_t cache_hits = 0;
    std::uint64_t tdr_resets = 0;
    std::size_t active_adapters = 0;
};

// Process-wide per-AdapterLuid shared ID3D11Device5 manager with multithread
// protection and generation-counted TDR reset & subscriber notification.
// Shared across WGC capture, Media Foundation DXGI camera, D3D11VA hardware
// decode, hardware video effects, and DX11 presentation/import.
class SharedD3d11DeviceManager final {
public:
    using ResetListener = std::function<void(LUID adapter_luid, std::uint64_t new_generation)>;

    static SharedD3d11DeviceManager& Instance();

    std::shared_ptr<SharedD3d11DeviceEntry> AcquireDefaultDevice();
    std::shared_ptr<SharedD3d11DeviceEntry> AcquireForAdapter(LUID adapter_luid);
    std::shared_ptr<SharedD3d11DeviceEntry> FindLiveEntryForDevice(
        const ID3D11Device* device) const noexcept;
    bool GetDefaultAdapterLuid(LUID* out_luid) noexcept;

    // Reports a device-removed (TDR) condition on `adapter_luid` for `generation`
    // or directly for a failed `ID3D11Device*`.
    // Retires the stale entry, increments generation, and notifies listeners.
    std::uint64_t ReportDeviceRemoved(LUID adapter_luid, std::uint64_t failed_generation);
    std::uint64_t ReportDeviceRemoved(const ID3D11Device* failed_device,
                                      std::uint64_t failed_generation = 0);

    std::uint64_t RegisterResetListener(ResetListener listener);
    void UnregisterResetListener(std::uint64_t listener_id);

    SharedD3d11Diagnostics GetDiagnostics() const noexcept;
    void ClearAll();

private:
    SharedD3d11DeviceManager() = default;
    std::shared_ptr<SharedD3d11DeviceEntry> CreateDeviceForAdapter(IDXGIAdapter1* adapter);
    void NotifyListeners(LUID adapter_luid, std::uint64_t new_generation);

    mutable std::mutex mutex_;
    struct AdapterRecord {
        LUID luid{0, 0};
        std::weak_ptr<SharedD3d11DeviceEntry> entry;
    };
    std::vector<AdapterRecord> adapters_;
    LUID default_luid_{0, 0};
    bool has_default_luid_ = false;
    std::atomic<std::uint64_t> cached_default_luid_packed_{0};
    std::uint64_t generation_ = 0;
    std::uint64_t next_listener_id_ = 1;
    struct ListenerSlot {
        std::uint64_t id = 0;
        ResetListener fn;
    };
    std::vector<ListenerSlot> listeners_;

    std::uint64_t devices_created_ = 0;
    std::uint64_t cache_hits_ = 0;
    std::uint64_t tdr_resets_ = 0;
};

} // namespace livekit::win
