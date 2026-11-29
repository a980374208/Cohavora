#include "src/platform/screen_lock_monitor.h"

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>

namespace MeetingUI::Platform {
namespace {

class ScreenLockMonitorMac final : public ScreenLockMonitor {
public:
    explicit ScreenLockMonitorMac(QObject *parent = nullptr)
        : ScreenLockMonitor(parent) {
    }

    ~ScreenLockMonitorMac() override {
        stop();
    }

    bool start() override {
        if (_started) {
            return true;
        }
        _started = true;
        QPointer<ScreenLockMonitorMac> guard(this);
        NSNotificationCenter *distCenter = [NSDistributedNotificationCenter defaultCenter];
        _lockObserver = [distCenter addObserverForName:@"com.apple.screenIsLocked"
                                                object:nil
                                                 queue:nil
                                            usingBlock:^(NSNotification *) {
            QMetaObject::invokeMethod(guard, [guard] {
                if (guard) {
                    guard->updateLockState(true);
                }
            }, Qt::QueuedConnection);
        }];
        _unlockObserver = [distCenter addObserverForName:@"com.apple.screenIsUnlocked"
                                                  object:nil
                                                   queue:nil
                                              usingBlock:^(NSNotification *) {
            QMetaObject::invokeMethod(guard, [guard] {
                if (guard) {
                    guard->updateLockState(false);
                }
            }, Qt::QueuedConnection);
        }];
        NSNotificationCenter *wsCenter = [[NSWorkspace sharedWorkspace] notificationCenter];
        _resignObserver = [wsCenter addObserverForName:NSWorkspaceSessionDidResignActiveNotification
                                                object:nil
                                                 queue:nil
                                            usingBlock:^(NSNotification *) {
            QMetaObject::invokeMethod(guard, [guard] {
                if (guard) {
                    guard->updateLockState(true);
                }
            }, Qt::QueuedConnection);
        }];
        _becomeObserver = [wsCenter addObserverForName:NSWorkspaceSessionDidBecomeActiveNotification
                                                object:nil
                                                 queue:nil
                                            usingBlock:^(NSNotification *) {
            QMetaObject::invokeMethod(guard, [guard] {
                if (guard) {
                    guard->updateLockState(false);
                }
            }, Qt::QueuedConnection);
        }];
        return true;
    }

    void stop() override {
        if (!_started) {
            return;
        }
        NSNotificationCenter *distCenter = [NSDistributedNotificationCenter defaultCenter];
        if (_lockObserver) {
            [distCenter removeObserver:_lockObserver];
            _lockObserver = nil;
        }
        if (_unlockObserver) {
            [distCenter removeObserver:_unlockObserver];
            _unlockObserver = nil;
        }
        NSNotificationCenter *wsCenter = [[NSWorkspace sharedWorkspace] notificationCenter];
        if (_resignObserver) {
            [wsCenter removeObserver:_resignObserver];
            _resignObserver = nil;
        }
        if (_becomeObserver) {
            [wsCenter removeObserver:_becomeObserver];
            _becomeObserver = nil;
        }
        _started = false;
    }

    [[nodiscard]] bool isLocked() const override {
        return _locked;
    }

    [[nodiscard]] bool isSupported() const override {
        return true;
    }

private:
    void updateLockState(bool locked) {
        if (_locked == locked) {
            return;
        }
        _locked = locked;
        emit lockStateChanged(_locked);
    }

    id _lockObserver = nil;
    id _unlockObserver = nil;
    id _resignObserver = nil;
    id _becomeObserver = nil;
    bool _started = false;
    bool _locked = false;
};

} // namespace

std::unique_ptr<ScreenLockMonitor> CreateScreenLockMonitor(QObject *parent) {
    return std::make_unique<ScreenLockMonitorMac>(parent);
}

} // namespace MeetingUI::Platform
