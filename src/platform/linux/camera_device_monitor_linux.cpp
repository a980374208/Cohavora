// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/camera_device_monitor.h"

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QSocketNotifier>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include <cerrno>
#include <cstring>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>

namespace MeetingUI::Platform {
namespace {

constexpr int kHotplugDebounceMs = 250;

bool IsVideo4LinuxChangePacket(const QByteArray &packet) {
    bool hasVideo4Linux = false;
    bool hasAction = false;
    const auto parts = packet.split('\0');
    for (const auto &part : parts) {
        if (part == "SUBSYSTEM=video4linux") {
            hasVideo4Linux = true;
        } else if (part == "ACTION=add" || part == "ACTION=remove") {
            hasAction = true;
        }
        if (hasVideo4Linux && hasAction) {
            return true;
        }
    }
    return false;
}

QStringList CurrentVideoDeviceNodes() {
    return QDir(QStringLiteral("/dev"))
        .entryList(QStringList{QStringLiteral("video*")}, QDir::System | QDir::Files);
}

} // namespace

class CameraDeviceMonitorLinux final : public CameraDeviceMonitor {
    Q_OBJECT
public:
    explicit CameraDeviceMonitorLinux(QObject *parent = nullptr)
        : CameraDeviceMonitor(parent) {
        _debounceTimer.setSingleShot(true);
        _debounceTimer.setInterval(kHotplugDebounceMs);
        connect(&_debounceTimer, &QTimer::timeout, this, &CameraDeviceMonitor::devicesChanged);
    }

    ~CameraDeviceMonitorLinux() override {
        stop();
    }

    bool start() override {
        if (_started) {
            return _supported;
        }
        if (startNetlinkMonitor() || startDevWatcherFallback()) {
            _started = true;
            _supported = true;
            return true;
        }
        _started = false;
        _supported = false;
        return false;
    }

    void stop() override {
        _debounceTimer.stop();
        if (_notifier) {
            _notifier->setEnabled(false);
            delete _notifier;
            _notifier = nullptr;
        }
        if (_netlinkFd >= 0) {
            ::close(_netlinkFd);
            _netlinkFd = -1;
        }
        if (_devWatcher) {
            delete _devWatcher;
            _devWatcher = nullptr;
        }
        _lastDevNodes.clear();
        _started = false;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

private slots:
    void onNetlinkReadable() {
        if (_netlinkFd < 0) {
            return;
        }
        char buffer[4096];
        bool matched = false;
        for (;;) {
            const ssize_t n = ::recv(_netlinkFd, buffer, sizeof(buffer), 0);
            if (n <= 0) {
                if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                    break;
                }
                break;
            }
            const QByteArray packet(buffer, static_cast<int>(n));
            if (IsVideo4LinuxChangePacket(packet)) {
                matched = true;
            }
        }
        if (matched) {
            _debounceTimer.start();
        }
    }

    void onDevDirectoryChanged() {
        const auto current = CurrentVideoDeviceNodes();
        if (current != _lastDevNodes) {
            _lastDevNodes = current;
            _debounceTimer.start();
        }
    }

private:
    bool startNetlinkMonitor() {
        const int fd = ::socket(PF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
        if (fd < 0) {
            return false;
        }
        sockaddr_nl addr{};
        addr.nl_family = AF_NETLINK;
        addr.nl_pid = 0;
        addr.nl_groups = 1;
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
            ::close(fd);
            return false;
        }
        _netlinkFd = fd;
        _notifier = new QSocketNotifier(_netlinkFd, QSocketNotifier::Read, this);
        connect(_notifier, &QSocketNotifier::activated, this, &CameraDeviceMonitorLinux::onNetlinkReadable);
        return true;
    }

    bool startDevWatcherFallback() {
        auto *watcher = new QFileSystemWatcher(this);
        if (!watcher->addPath(QStringLiteral("/dev"))) {
            delete watcher;
            return false;
        }
        _lastDevNodes = CurrentVideoDeviceNodes();
        _devWatcher = watcher;
        connect(_devWatcher, &QFileSystemWatcher::directoryChanged,
            this, &CameraDeviceMonitorLinux::onDevDirectoryChanged);
        return true;
    }

    QTimer _debounceTimer;
    QSocketNotifier *_notifier = nullptr;
    QFileSystemWatcher *_devWatcher = nullptr;
    QStringList _lastDevNodes;
    int _netlinkFd = -1;
    bool _started = false;
    bool _supported = false;
};

std::unique_ptr<CameraDeviceMonitor> CreateCameraDeviceMonitor(QObject *parent) {
    return std::make_unique<CameraDeviceMonitorLinux>(parent);
}

} // namespace MeetingUI::Platform

#include "camera_device_monitor_linux.moc"
