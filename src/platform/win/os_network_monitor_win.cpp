// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include "src/platform/os_network_monitor.h"

#include <QtCore/QTimer>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <tuple>
#include <utility>

namespace MeetingUI::Platform {
namespace {
using cohavora::network::PathHint;
using cohavora::network::PathPresence;

struct RouteKey {
    std::uint64_t interfaceId = 0;
    std::array<std::uint8_t, 16> gateway{};
    bool operator==(const RouteKey&) const = default;
};
using DefaultPaths = std::array<std::optional<RouteKey>, 2>;

std::optional<DefaultPaths> ReadDefaultPaths() {
    PMIB_IPFORWARD_TABLE2 table = nullptr;
    if (GetIpForwardTable2(AF_UNSPEC, &table) != NO_ERROR || !table) return {};
    const std::unique_ptr<MIB_IPFORWARD_TABLE2, decltype(&FreeMibTable)> guard(table, &FreeMibTable);
    DefaultPaths paths{};
    std::array<std::uint64_t, 2> costs{};
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& row = table->Table[i];
        const auto family = row.DestinationPrefix.Prefix.si_family;
        if (row.DestinationPrefix.PrefixLength != 0 || (family != AF_INET && family != AF_INET6)) continue;
        MIB_IPINTERFACE_ROW interfaceRow{};
        InitializeIpInterfaceEntry(&interfaceRow);
        interfaceRow.Family = family;
        interfaceRow.InterfaceLuid = row.InterfaceLuid;
        if (GetIpInterfaceEntry(&interfaceRow) != NO_ERROR || !interfaceRow.Connected) continue;

        RouteKey key;
        key.interfaceId = row.InterfaceLuid.Value;
        if (family == AF_INET) {
            std::memcpy(key.gateway.data(), &row.NextHop.Ipv4.sin_addr, sizeof(IN_ADDR));
        } else {
            std::memcpy(key.gateway.data(), &row.NextHop.Ipv6.sin6_addr, sizeof(IN6_ADDR));
        }
        const auto cost = std::uint64_t(row.Metric) + interfaceRow.Metric;
        const auto index = family == AF_INET ? 0 : 1;
        auto& selected = paths[index];
        if (!selected || std::tie(cost, key.interfaceId, key.gateway) <
                std::tie(costs[index], selected->interfaceId, selected->gateway)) {
            selected = key;
            costs[index] = cost;
        }
    }
    return paths;
}

class NetworkMonitor final : public QObject {
public:
    explicit NetworkMonitor(std::function<void(PathHint)> onHint) : onHint_(std::move(onHint)) {
        timer_.setSingleShot(true);
        timer_.setInterval(350);
        connect(&timer_, &QTimer::timeout, this, [this] {
            sampleQueued_ = false;
            sample();
        });
    }
    ~NetworkMonitor() override {
        if (interfaceNotification_) CancelMibChangeNotify2(interfaceNotification_);
        if (routeNotification_) CancelMibChangeNotify2(routeNotification_);
    }
    bool start() {
        if (NotifyRouteChange2(AF_UNSPEC, routeChanged, this, FALSE, &routeNotification_) != NO_ERROR ||
            NotifyIpInterfaceChange(AF_UNSPEC, interfaceChanged, this, FALSE, &interfaceNotification_) != NO_ERROR)
            return false;
        queueSample();
        return true;
    }
private:
    static void CALLBACK routeChanged(void* context, PMIB_IPFORWARD_ROW2, MIB_NOTIFICATION_TYPE) {
        static_cast<NetworkMonitor*>(context)->queueSample();
    }
    static void CALLBACK interfaceChanged(void* context, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE) {
        static_cast<NetworkMonitor*>(context)->queueSample();
    }
    void queueSample() {
        if (sampleQueued_.exchange(true)) return;
        if (!QMetaObject::invokeMethod(this, [this] { timer_.start(); }, Qt::QueuedConnection)) {
            sampleQueued_ = false;
        }
    }
    void sample() {
        auto paths = ReadDefaultPaths();
        if (!paths) return;
        const auto next = ((*paths)[0] || (*paths)[1]) ? PathPresence::Present : PathPresence::Missing;
        const auto hint = cohavora::network::ObservePath(presence_, next,
            previous_ && *previous_ != *paths);
        presence_ = next;
        previous_ = std::move(paths);
        if (hint != PathHint::None) onHint_(hint);
    }
    HANDLE interfaceNotification_ = nullptr;
    HANDLE routeNotification_ = nullptr;
    std::atomic_bool sampleQueued_{false};
    QTimer timer_;
    const std::function<void(PathHint)> onHint_;
    std::optional<DefaultPaths> previous_;
    PathPresence presence_ = PathPresence::Unknown;
};
} // namespace

std::unique_ptr<QObject> ObserveDefaultNetworkPath(std::function<void(PathHint)> onHint) {
    auto monitor = std::make_unique<NetworkMonitor>(std::move(onHint));
    if (!monitor->start()) return {};
    return monitor;
}
} // namespace MeetingUI::Platform
