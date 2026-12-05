// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "src/platform/os_network_monitor.h"

#include <QtCore/QMetaObject>

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <array>
#include <atomic>
#include <limits>
#include <optional>
#include <thread>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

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

class ScopedFd final {
public:
    ScopedFd() = default;
    explicit ScopedFd(int fd) noexcept : fd_(fd) {}
    ~ScopedFd() { reset(); }

    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;

    ScopedFd(ScopedFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    ScopedFd& operator=(ScopedFd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }

    void reset(int fd = -1) noexcept {
        if (fd_ >= 0) {
            ::close(fd_);
        }
        fd_ = fd;
    }

    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }

private:
    int fd_ = -1;
};

template <typename Payload, typename Fn>
bool DumpNetlinkTable(int sock, std::uint16_t type, std::uint32_t seq, std::uint8_t family, Fn&& onMessage) {
    struct Request {
        nlmsghdr header{};
        Payload payload{};
    } req{};
    req.header.nlmsg_len = NLMSG_LENGTH(sizeof(Payload));
    req.header.nlmsg_type = type;
    req.header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    req.header.nlmsg_seq = seq;
    std::memcpy(&req.payload, &family, sizeof(family));

    sockaddr_nl kernel{};
    kernel.nl_family = AF_NETLINK;
    ssize_t sent = 0;
    do {
        sent = ::sendto(sock, &req, req.header.nlmsg_len, 0,
                        reinterpret_cast<const sockaddr*>(&kernel), sizeof(kernel));
    } while (sent < 0 && errno == EINTR);
    if (sent < 0 || static_cast<std::size_t>(sent) != req.header.nlmsg_len) {
        return false;
    }

    std::vector<char> buffer(16 * 1024);
    for (;;) {
        sockaddr_nl peer{};
        socklen_t peerLen = sizeof(peer);
        const ssize_t received = ::recvfrom(
            sock, buffer.data(), buffer.size(), 0,
            reinterpret_cast<sockaddr*>(&peer), &peerLen);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (received == 0) {
            return false;
        }
        if (peerLen >= sizeof(peer) && peer.nl_pid != 0) {
            continue;
        }

        int remaining = static_cast<int>(received);
        for (const auto* hdr = reinterpret_cast<const nlmsghdr*>(buffer.data());
             NLMSG_OK(hdr, remaining);
             hdr = NLMSG_NEXT(hdr, remaining)) {
            if (hdr->nlmsg_seq != seq) {
                continue;
            }
            if (hdr->nlmsg_type == NLMSG_DONE) {
                return true;
            }
            if (hdr->nlmsg_type == NLMSG_ERROR) {
                if (hdr->nlmsg_len >= NLMSG_LENGTH(sizeof(nlmsgerr))) {
                    const auto* err = static_cast<const nlmsgerr*>(NLMSG_DATA(hdr));
                    if (err->error == 0) {
                        return true;
                    }
                }
                return false;
            }
            onMessage(hdr);
        }
    }
}

std::optional<DefaultPaths> ReadDefaultPaths() {
    ScopedFd sock(::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE));
    if (!sock.valid()) {
        return {};
    }

    timeval timeout{};
    timeout.tv_sec = 0;
    timeout.tv_usec = 500 * 1000;
    ::setsockopt(sock.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    sockaddr_nl local{};
    local.nl_family = AF_NETLINK;
    if (::bind(sock.get(), reinterpret_cast<const sockaddr*>(&local), sizeof(local)) < 0) {
        return {};
    }

    std::unordered_set<int> activeIfaces;
    const bool linksOk = DumpNetlinkTable<ifinfomsg>(
        sock.get(), RTM_GETLINK, 1, AF_UNSPEC,
        [&](const nlmsghdr* hdr) {
            if (hdr->nlmsg_type != RTM_NEWLINK ||
                hdr->nlmsg_len < NLMSG_LENGTH(sizeof(ifinfomsg))) {
                return;
            }
            const auto* ifi = static_cast<const ifinfomsg*>(NLMSG_DATA(hdr));
            const bool up = (ifi->ifi_flags & IFF_UP) != 0;
            const bool running = (ifi->ifi_flags & IFF_RUNNING) != 0;
            const bool loopback = (ifi->ifi_flags & IFF_LOOPBACK) != 0;
            if (up && running && !loopback && ifi->ifi_index > 0) {
                activeIfaces.insert(ifi->ifi_index);
            }
        });
    if (!linksOk) {
        return {};
    }

    DefaultPaths paths{};
    std::array<std::uint64_t, 2> costs{
        std::numeric_limits<std::uint64_t>::max(),
        std::numeric_limits<std::uint64_t>::max()
    };

    const bool routesOk = DumpNetlinkTable<rtmsg>(
        sock.get(), RTM_GETROUTE, 2, AF_UNSPEC,
        [&](const nlmsghdr* hdr) {
            if (hdr->nlmsg_type != RTM_NEWROUTE ||
                hdr->nlmsg_len < NLMSG_LENGTH(sizeof(rtmsg))) {
                return;
            }
            const auto* rtm = static_cast<const rtmsg*>(NLMSG_DATA(hdr));
            if (rtm->rtm_dst_len != 0 || rtm->rtm_type != RTN_UNICAST ||
                (rtm->rtm_family != AF_INET && rtm->rtm_family != AF_INET6)) {
                return;
            }

            std::uint32_t table = rtm->rtm_table;
            std::int32_t oif = 0;
            std::uint32_t priority = 0;
            std::array<std::uint8_t, 16> gateway{};

            int attrLen = static_cast<int>(RTM_PAYLOAD(hdr));
            for (const rtattr* attr = RTM_RTA(rtm); RTA_OK(attr, attrLen); attr = RTA_NEXT(attr, attrLen)) {
                if (attr->rta_type == RTA_TABLE && RTA_PAYLOAD(attr) >= sizeof(std::uint32_t)) {
                    std::memcpy(&table, RTA_DATA(attr), sizeof(table));
                } else if (attr->rta_type == RTA_OIF && RTA_PAYLOAD(attr) >= sizeof(std::int32_t)) {
                    std::memcpy(&oif, RTA_DATA(attr), sizeof(oif));
                } else if (attr->rta_type == RTA_PRIORITY && RTA_PAYLOAD(attr) >= sizeof(std::uint32_t)) {
                    std::memcpy(&priority, RTA_DATA(attr), sizeof(priority));
                } else if (attr->rta_type == RTA_GATEWAY) {
                    const std::size_t expected = rtm->rtm_family == AF_INET
                        ? sizeof(in_addr)
                        : sizeof(in6_addr);
                    if (RTA_PAYLOAD(attr) >= expected) {
                        std::memcpy(gateway.data(), RTA_DATA(attr), expected);
                    }
                }
            }

            if (table != RT_TABLE_MAIN || oif <= 0 || activeIfaces.count(oif) == 0) {
                return;
            }

            RouteKey key;
            key.interfaceId = static_cast<std::uint64_t>(oif);
            key.gateway = gateway;

            const auto cost = static_cast<std::uint64_t>(priority);
            const auto index = (rtm->rtm_family == AF_INET) ? 0 : 1;
            auto& selected = paths[index];
            if (!selected || std::tie(cost, key.interfaceId, key.gateway) <
                    std::tie(costs[index], selected->interfaceId, selected->gateway)) {
                selected = key;
                costs[index] = cost;
            }
        });
    if (!routesOk) {
        return {};
    }

    return paths;
}

class NetworkMonitor final : public QObject {
public:
    explicit NetworkMonitor(std::function<void(PathHint)> onHint)
        : alive_(std::make_shared<std::atomic_bool>(true))
        , onHint_(std::move(onHint)) {
        timer_.setSingleShot(true);
        timer_.setInterval(350);
        connect(&timer_, &QTimer::timeout, this, [this] {
            sampleQueued_.store(false, std::memory_order_release);
            sample();
        });
    }

    ~NetworkMonitor() override {
        stop();
    }

    bool start() {
        nlFd_.reset(::socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE));
        if (!nlFd_.valid()) {
            return false;
        }
        wakeFd_.reset(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
        if (!wakeFd_.valid()) {
            nlFd_.reset();
            return false;
        }

        sockaddr_nl addr{};
        addr.nl_family = AF_NETLINK;
        addr.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV6_IFADDR |
            RTMGRP_IPV4_ROUTE | RTMGRP_IPV6_ROUTE;
        if (::bind(nlFd_.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
            wakeFd_.reset();
            nlFd_.reset();
            return false;
        }

        worker_ = std::thread([this] { workerLoop(); });
        queueSample();
        return true;
    }

private:
    void stop() {
        if (alive_) {
            alive_->store(false, std::memory_order_release);
        }
        timer_.stop();
        if (wakeFd_.valid()) {
            const std::uint64_t one = 1;
            const ssize_t ignored = ::write(wakeFd_.get(), &one, sizeof(one));
            (void)ignored;
        }
        if (worker_.joinable()) {
            worker_.join();
        }
        wakeFd_.reset();
        nlFd_.reset();
    }

    void workerLoop() {
        std::array<char, 8192> drain{};
        pollfd fds[2]{};
        fds[0].fd = nlFd_.get();
        fds[0].events = POLLIN;
        fds[1].fd = wakeFd_.get();
        fds[1].events = POLLIN;

        while (alive_->load(std::memory_order_acquire)) {
            const int rc = ::poll(fds, 2, -1);
            if (rc < 0) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (fds[1].revents != 0) {
                break;
            }
            if (fds[0].revents & (POLLIN | POLLERR)) {
                bool sawEvent = false;
                for (;;) {
                    const ssize_t n = ::recv(nlFd_.get(), drain.data(), drain.size(), MSG_DONTWAIT);
                    if (n > 0) {
                        sawEvent = true;
                        continue;
                    }
                    if (n < 0 && errno == EINTR) {
                        continue;
                    }
                    if (n < 0 && errno == ENOBUFS) {
                        sawEvent = true;
                        continue;
                    }
                    break;
                }
                if (sawEvent) {
                    queueSample();
                }
            }
        }
    }

    void queueSample() {
        if (!alive_->load(std::memory_order_acquire)) {
            return;
        }
        if (sampleQueued_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        QPointer<NetworkMonitor> guard(this);
        auto alive = alive_;
        if (!QMetaObject::invokeMethod(this, [guard, alive] {
            if (alive->load(std::memory_order_acquire) && guard) {
                guard->timer_.start();
            }
        }, Qt::QueuedConnection)) {
            sampleQueued_.store(false, std::memory_order_release);
        }
    }

    void sample() {
        auto paths = ReadDefaultPaths();
        if (!paths) {
            return;
        }
        const auto next = ((*paths)[0] || (*paths)[1]) ? PathPresence::Present : PathPresence::Missing;
        const auto hint = cohavora::network::ObservePath(
            presence_, next, previous_ && *previous_ != *paths);
        presence_ = next;
        previous_ = std::move(paths);
        if (hint != PathHint::None && onHint_) {
            onHint_(hint);
        }
    }

    ScopedFd nlFd_;
    ScopedFd wakeFd_;
    std::shared_ptr<std::atomic_bool> alive_;
    std::thread worker_;
    std::atomic_bool sampleQueued_{false};
    QTimer timer_;
    const std::function<void(PathHint)> onHint_;
    std::optional<DefaultPaths> previous_;
    PathPresence presence_ = PathPresence::Unknown;
};

} // namespace

std::unique_ptr<QObject> ObserveDefaultNetworkPath(std::function<void(PathHint)> onHint) {
    auto monitor = std::make_unique<NetworkMonitor>(std::move(onHint));
    if (!monitor->start()) {
        return {};
    }
    return monitor;
}

} // namespace MeetingUI::Platform
