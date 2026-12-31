// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/global_ptt_monitor.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>

#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <CoreFoundation/CoreFoundation.h>

#include <optional>

namespace MeetingUI::Platform {
namespace {

constexpr int kHoldWatchdogIntervalMs = 50;

bool IsHeadlessQtPlatform() {
    if (!QCoreApplication::instance()) {
        return true;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    return platform.contains(QStringLiteral("offscreen")) ||
           platform.contains(QStringLiteral("minimal"));
}

bool HasListenEventAccess() {
    if (IsHeadlessQtPlatform()) {
        return false;
    }
    if (@available(macOS 10.15, *)) {
        return CGPreflightListenEventAccess();
    }
    return true;
}

void RequestListenEventAccessOncePerSession() {
    if (IsHeadlessQtPlatform()) {
        return;
    }
    if (@available(macOS 10.15, *)) {
        static bool requested = false;
        if (!requested && !CGPreflightListenEventAccess()) {
            requested = true;
            (void)CGRequestListenEventAccess();
        }
    }
}

std::optional<uint32_t> QtKeyToMacKeyCode(int qtKey) {
    switch (qtKey) {
    case Qt::Key_A: return kVK_ANSI_A;
    case Qt::Key_B: return kVK_ANSI_B;
    case Qt::Key_C: return kVK_ANSI_C;
    case Qt::Key_D: return kVK_ANSI_D;
    case Qt::Key_E: return kVK_ANSI_E;
    case Qt::Key_F: return kVK_ANSI_F;
    case Qt::Key_G: return kVK_ANSI_G;
    case Qt::Key_H: return kVK_ANSI_H;
    case Qt::Key_I: return kVK_ANSI_I;
    case Qt::Key_J: return kVK_ANSI_J;
    case Qt::Key_K: return kVK_ANSI_K;
    case Qt::Key_L: return kVK_ANSI_L;
    case Qt::Key_M: return kVK_ANSI_M;
    case Qt::Key_N: return kVK_ANSI_N;
    case Qt::Key_O: return kVK_ANSI_O;
    case Qt::Key_P: return kVK_ANSI_P;
    case Qt::Key_Q: return kVK_ANSI_Q;
    case Qt::Key_R: return kVK_ANSI_R;
    case Qt::Key_S: return kVK_ANSI_S;
    case Qt::Key_T: return kVK_ANSI_T;
    case Qt::Key_U: return kVK_ANSI_U;
    case Qt::Key_V: return kVK_ANSI_V;
    case Qt::Key_W: return kVK_ANSI_W;
    case Qt::Key_X: return kVK_ANSI_X;
    case Qt::Key_Y: return kVK_ANSI_Y;
    case Qt::Key_Z: return kVK_ANSI_Z;
    case Qt::Key_0: return kVK_ANSI_0;
    case Qt::Key_1: return kVK_ANSI_1;
    case Qt::Key_2: return kVK_ANSI_2;
    case Qt::Key_3: return kVK_ANSI_3;
    case Qt::Key_4: return kVK_ANSI_4;
    case Qt::Key_5: return kVK_ANSI_5;
    case Qt::Key_6: return kVK_ANSI_6;
    case Qt::Key_7: return kVK_ANSI_7;
    case Qt::Key_8: return kVK_ANSI_8;
    case Qt::Key_9: return kVK_ANSI_9;
    case Qt::Key_F1: return kVK_F1;
    case Qt::Key_F2: return kVK_F2;
    case Qt::Key_F3: return kVK_F3;
    case Qt::Key_F4: return kVK_F4;
    case Qt::Key_F5: return kVK_F5;
    case Qt::Key_F6: return kVK_F6;
    case Qt::Key_F7: return kVK_F7;
    case Qt::Key_F8: return kVK_F8;
    case Qt::Key_F9: return kVK_F9;
    case Qt::Key_F10: return kVK_F10;
    case Qt::Key_F11: return kVK_F11;
    case Qt::Key_F12: return kVK_F12;
    case Qt::Key_F13: return kVK_F13;
    case Qt::Key_F14: return kVK_F14;
    case Qt::Key_F15: return kVK_F15;
    case Qt::Key_F16: return kVK_F16;
    case Qt::Key_F17: return kVK_F17;
    case Qt::Key_F18: return kVK_F18;
    case Qt::Key_F19: return kVK_F19;
    case Qt::Key_F20: return kVK_F20;
    case Qt::Key_Space: return kVK_Space;
    case Qt::Key_Control: return kVK_Command;
    case Qt::Key_Meta: return kVK_Control;
    case Qt::Key_Alt:
    case Qt::Key_AltGr: return kVK_Option;
    case Qt::Key_Shift: return kVK_Shift;
    case Qt::Key_CapsLock: return kVK_CapsLock;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return kVK_Tab;
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde: return kVK_ANSI_Grave;
    case Qt::Key_Escape: return kVK_Escape;
    case Qt::Key_Return:
    case Qt::Key_Enter: return kVK_Return;
    case Qt::Key_Backspace: return kVK_Delete;
    case Qt::Key_Delete: return kVK_ForwardDelete;
    case Qt::Key_Home: return kVK_Home;
    case Qt::Key_End: return kVK_End;
    case Qt::Key_PageUp: return kVK_PageUp;
    case Qt::Key_PageDown: return kVK_PageDown;
    case Qt::Key_Left: return kVK_LeftArrow;
    case Qt::Key_Right: return kVK_RightArrow;
    case Qt::Key_Down: return kVK_DownArrow;
    case Qt::Key_Up: return kVK_UpArrow;
    case Qt::Key_Minus:
    case Qt::Key_Underscore: return kVK_ANSI_Minus;
    case Qt::Key_Equal:
    case Qt::Key_Plus: return kVK_ANSI_Equal;
    case Qt::Key_BracketLeft:
    case Qt::Key_BraceLeft: return kVK_ANSI_LeftBracket;
    case Qt::Key_BracketRight:
    case Qt::Key_BraceRight: return kVK_ANSI_RightBracket;
    case Qt::Key_Backslash:
    case Qt::Key_Bar: return kVK_ANSI_Backslash;
    case Qt::Key_Semicolon:
    case Qt::Key_Colon: return kVK_ANSI_Semicolon;
    case Qt::Key_Apostrophe:
    case Qt::Key_QuoteDbl: return kVK_ANSI_Quote;
    case Qt::Key_Comma:
    case Qt::Key_Less: return kVK_ANSI_Comma;
    case Qt::Key_Period:
    case Qt::Key_Greater: return kVK_ANSI_Period;
    case Qt::Key_Slash:
    case Qt::Key_Question: return kVK_ANSI_Slash;
    default: return std::nullopt;
    }
}

std::optional<uint32_t> ResolveMacKeyCode(const GlobalPttBinding &binding) {
    if (binding.mouseButton != 0) {
        return std::nullopt;
    }
    if (binding.nativeScanOrVk != 0) {
        return binding.nativeScanOrVk;
    }
    return QtKeyToMacKeyCode(binding.qtKey);
}

bool IsSupportedMacMouseButton(int mouseButton) {
    return mouseButton == Qt::MiddleButton ||
           mouseButton == Qt::BackButton ||
           mouseButton == Qt::ForwardButton;
}

bool HasValidMacNativeBinding(
    const GlobalPttBinding &binding,
    const std::optional<uint32_t> &resolvedKeyCode) {
    if (binding.mouseButton != 0) {
        return IsSupportedMacMouseButton(binding.mouseButton);
    }
    return resolvedKeyCode.has_value();
}

bool MatchesMacKeyCode(int64_t rawCode, uint32_t targetCode) {
    if (rawCode < 0) {
        return false;
    }
    if (static_cast<uint32_t>(rawCode) == targetCode) {
        return true;
    }
    switch (targetCode) {
    case kVK_Command:
        return rawCode == kVK_RightCommand;
    case kVK_Shift:
        return rawCode == kVK_RightShift;
    case kVK_Option:
        return rawCode == kVK_RightOption;
    case kVK_Control:
        return rawCode == kVK_RightControl;
    default:
        return false;
    }
}

QString FormatMacBindingDisplay(const GlobalPttBinding &binding) {
    if (binding.mouseButton != 0) {
        switch (binding.mouseButton) {
        case Qt::BackButton:
            return QCoreApplication::translate("MeetingUI", "Mouse 4");
        case Qt::ForwardButton:
            return QCoreApplication::translate("MeetingUI", "Mouse 5");
        case Qt::MiddleButton:
            return QCoreApplication::translate("MeetingUI", "Mouse 3");
        default:
            return QCoreApplication::translate("MeetingUI", "Mouse Button");
        }
    }
    switch (binding.qtKey) {
    case Qt::Key_Control:
        return QStringLiteral("Command");
    case Qt::Key_Meta:
        return QStringLiteral("Control");
    case Qt::Key_Alt:
    case Qt::Key_AltGr:
        return QStringLiteral("Option");
    case Qt::Key_Shift:
        return QStringLiteral("Shift");
    case Qt::Key_CapsLock:
        return QStringLiteral("Caps Lock");
    case Qt::Key_Space:
        return QStringLiteral("Space");
    case Qt::Key_Tab:
        return QStringLiteral("Tab");
    case Qt::Key_QuoteLeft:
        return QStringLiteral("`");
    case Qt::Key_Escape:
        return QStringLiteral("Esc");
    default:
        break;
    }
    if (binding.qtKey != 0) {
        const QString text = QKeySequence(binding.qtKey).toString(QKeySequence::NativeText);
        if (!text.isEmpty()) {
            return text;
        }
    }
    return QStringLiteral("V");
}

bool SameBinding(const GlobalPttBinding &a, const GlobalPttBinding &b) {
    return a.qtKey == b.qtKey &&
           a.nativeScanOrVk == b.nativeScanOrVk &&
           a.mouseButton == b.mouseButton;
}

class GlobalPttMonitorMac final : public GlobalPttMonitor {
public:
    explicit GlobalPttMonitorMac(QObject *parent = nullptr)
        : GlobalPttMonitor(parent)
        , resolvedKeyCode_(ResolveMacKeyCode(binding_))
        , capability_((HasListenEventAccess() && HasValidMacNativeBinding(binding_, resolvedKeyCode_))
                          ? GlobalPttCapability::GlobalNative
                          : GlobalPttCapability::WindowFocusedOnly) {
        watchdogTimer_.setInterval(kHoldWatchdogIntervalMs);
        connect(&watchdogTimer_, &QTimer::timeout, this, [this] {
            if (!pressed_) {
                watchdogTimer_.stop();
                return;
            }
            if (capability_ == GlobalPttCapability::GlobalNative && !isBindingPhysicallyDown()) {
                setPressedState(false);
            }
        });
    }

    ~GlobalPttMonitorMac() override {
        watchdogTimer_.stop();
        teardownEventTap();
        pressed_ = false;
    }

    void setBinding(const GlobalPttBinding &binding) override {
        if (SameBinding(binding_, binding)) {
            return;
        }
        if (pressed_) {
            setPressedState(false);
        }
        binding_ = binding;
        resolvedKeyCode_ = ResolveMacKeyCode(binding_);
        const bool validNative = HasListenEventAccess() &&
            HasValidMacNativeBinding(binding_, resolvedKeyCode_);
        if (!enabled_) {
            updateCapability(validNative
                                 ? GlobalPttCapability::GlobalNative
                                 : GlobalPttCapability::WindowFocusedOnly);
            return;
        }
        if (validNative && setupEventTap()) {
            updateCapability(GlobalPttCapability::GlobalNative);
        } else {
            teardownEventTap();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
        }
    }

    GlobalPttBinding binding() const override {
        return binding_;
    }

    void setEnabled(bool enabled) override {
        if (enabled_ == enabled) {
            return;
        }
        enabled_ = enabled;
        if (!enabled_) {
            if (pressed_) {
                setPressedState(false);
            }
            watchdogTimer_.stop();
            teardownEventTap();
            return;
        }

        if (!HasListenEventAccess()) {
            RequestListenEventAccessOncePerSession();
        }
        if (HasListenEventAccess() &&
            HasValidMacNativeBinding(binding_, resolvedKeyCode_) &&
            setupEventTap()) {
            updateCapability(GlobalPttCapability::GlobalNative);
        } else {
            teardownEventTap();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
        }
    }

    bool isEnabled() const override {
        return enabled_;
    }

    GlobalPttCapability capability() const override {
        return capability_;
    }

    bool isCurrentlyPressed() const override {
        return pressed_;
    }

    QString bindingDisplayText() const override {
        return FormatMacBindingDisplay(binding_);
    }

    void notifyFocusedKeyTransition(int qtKey, bool pressed) override {
        if (!enabled_ || capability_ != GlobalPttCapability::WindowFocusedOnly) {
            return;
        }
        if (binding_.mouseButton == 0 && qtKey != 0 && qtKey == binding_.qtKey) {
            setPressedState(pressed);
        }
    }

private:
    static CGEventRef eventTapCallback(
        CGEventTapProxy,
        CGEventType type,
        CGEventRef event,
        void *userInfo) {
        auto *self = static_cast<GlobalPttMonitorMac *>(userInfo);
        if (!self || !event) {
            return event;
        }
        if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
            if (self->eventTap_ && self->enabled_) {
                CGEventTapEnable(self->eventTap_, true);
                const bool stillDown = self->isBindingPhysicallyDown();
                if (QThread::currentThread() == self->thread()) {
                    if (self->pressed_ && !stillDown) {
                        self->setPressedState(false);
                    }
                } else {
                    QMetaObject::invokeMethod(
                        self,
                        [self] {
                            if (self->enabled_ && self->pressed_ && !self->isBindingPhysicallyDown()) {
                                self->setPressedState(false);
                            }
                        },
                        Qt::QueuedConnection);
                }
            }
            return event;
        }
        self->handleCgEvent(type, event);
        return event;
    }

    bool setupEventTap() {
        if (eventTap_) {
            return true;
        }
        const CGEventMask mask =
            CGEventMaskBit(kCGEventKeyDown) |
            CGEventMaskBit(kCGEventKeyUp) |
            CGEventMaskBit(kCGEventFlagsChanged) |
            CGEventMaskBit(kCGEventOtherMouseDown) |
            CGEventMaskBit(kCGEventOtherMouseUp);
        eventTap_ = CGEventTapCreate(
            kCGSessionEventTap,
            kCGHeadInsertEventTap,
            kCGEventTapOptionListenOnly,
            mask,
            &GlobalPttMonitorMac::eventTapCallback,
            this);
        if (!eventTap_) {
            return false;
        }
        runLoopSource_ = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, eventTap_, 0);
        if (!runLoopSource_) {
            CFMachPortInvalidate(eventTap_);
            CFRelease(eventTap_);
            eventTap_ = nullptr;
            return false;
        }
        CFRunLoopAddSource(CFRunLoopGetMain(), runLoopSource_, kCFRunLoopCommonModes);
        CGEventTapEnable(eventTap_, true);
        return true;
    }

    void teardownEventTap() {
        if (eventTap_) {
            CGEventTapEnable(eventTap_, false);
        }
        if (runLoopSource_) {
            CFRunLoopRemoveSource(CFRunLoopGetMain(), runLoopSource_, kCFRunLoopCommonModes);
            CFRelease(runLoopSource_);
            runLoopSource_ = nullptr;
        }
        if (eventTap_) {
            CFMachPortInvalidate(eventTap_);
            CFRelease(eventTap_);
            eventTap_ = nullptr;
        }
    }

    void handleCgEvent(CGEventType type, CGEventRef event) {
        if (!enabled_) {
            return;
        }
        std::optional<bool> transition;
        if (binding_.mouseButton != 0) {
            if (type == kCGEventOtherMouseDown || type == kCGEventOtherMouseUp) {
                const int64_t buttonNumber =
                    CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber);
                const bool matched =
                    (binding_.mouseButton == Qt::MiddleButton && buttonNumber == 2) ||
                    (binding_.mouseButton == Qt::BackButton && buttonNumber == 3) ||
                    (binding_.mouseButton == Qt::ForwardButton && buttonNumber == 4);
                if (matched) {
                    transition = (type == kCGEventOtherMouseDown);
                }
            }
        } else if (resolvedKeyCode_.has_value()) {
            if (type == kCGEventKeyDown || type == kCGEventKeyUp) {
                if (CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) != 0) {
                    return;
                }
                const int64_t keycode =
                    CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
                if (MatchesMacKeyCode(keycode, *resolvedKeyCode_)) {
                    transition = (type == kCGEventKeyDown);
                }
            } else if (type == kCGEventFlagsChanged) {
                const int64_t keycode =
                    CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
                if (MatchesMacKeyCode(keycode, *resolvedKeyCode_)) {
                    const CGEventFlags flags = CGEventGetFlags(event);
                    switch (*resolvedKeyCode_) {
                    case kVK_CapsLock:
                        transition = (flags & kCGEventFlagMaskAlphaShift) != 0;
                        break;
                    case kVK_Shift:
                    case kVK_RightShift:
                        transition = (flags & kCGEventFlagMaskShift) != 0;
                        break;
                    case kVK_Control:
                    case kVK_RightControl:
                        transition = (flags & kCGEventFlagMaskControl) != 0;
                        break;
                    case kVK_Option:
                    case kVK_RightOption:
                        transition = (flags & kCGEventFlagMaskAlternate) != 0;
                        break;
                    case kVK_Command:
                    case kVK_RightCommand:
                        transition = (flags & kCGEventFlagMaskCommand) != 0;
                        break;
                    default:
                        break;
                    }
                }
            }
        }

        if (!transition.has_value()) {
            return;
        }
        const bool nextPressed = *transition;
        if (QThread::currentThread() == thread()) {
            setPressedState(nextPressed);
        } else {
            QMetaObject::invokeMethod(
                this,
                [this, nextPressed] {
                    if (enabled_) {
                        setPressedState(nextPressed);
                    }
                },
                Qt::QueuedConnection);
        }
    }

    bool isBindingPhysicallyDown() const {
        if (binding_.mouseButton != 0) {
            CGMouseButton btn = kCGMouseButtonCenter;
            if (binding_.mouseButton == Qt::MiddleButton) {
                btn = kCGMouseButtonCenter;
            } else if (binding_.mouseButton == Qt::BackButton) {
                btn = static_cast<CGMouseButton>(3);
            } else if (binding_.mouseButton == Qt::ForwardButton) {
                btn = static_cast<CGMouseButton>(4);
            } else {
                return false;
            }
            return CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, btn);
        }
        if (!resolvedKeyCode_.has_value()) {
            return false;
        }
        const uint32_t target = *resolvedKeyCode_;
        if (CGEventSourceKeyState(
                kCGEventSourceStateCombinedSessionState,
                static_cast<CGKeyCode>(target))) {
            return true;
        }
        switch (target) {
        case kVK_Command:
            return CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, kVK_RightCommand);
        case kVK_Shift:
            return CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, kVK_RightShift);
        case kVK_Option:
            return CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, kVK_RightOption);
        case kVK_Control:
            return CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, kVK_RightControl);
        default:
            return false;
        }
    }

    void setPressedState(bool nextPressed) {
        if (pressed_ == nextPressed) {
            return;
        }
        pressed_ = nextPressed;
        if (pressed_) {
            if (capability_ == GlobalPttCapability::GlobalNative) {
                watchdogTimer_.start();
            }
            emit pttPressed();
        } else {
            watchdogTimer_.stop();
            emit pttReleased();
        }
    }

    void updateCapability(GlobalPttCapability nextCapability) {
        if (capability_ == nextCapability) {
            return;
        }
        capability_ = nextCapability;
        emit capabilityChanged(capability_);
    }

    GlobalPttBinding binding_{};
    std::optional<uint32_t> resolvedKeyCode_;
    GlobalPttCapability capability_ = GlobalPttCapability::WindowFocusedOnly;
    CFMachPortRef eventTap_ = nullptr;
    CFRunLoopSourceRef runLoopSource_ = nullptr;
    QTimer watchdogTimer_;
    bool enabled_ = false;
    bool pressed_ = false;
};

} // namespace

std::unique_ptr<GlobalPttMonitor> GlobalPttMonitor::create(QObject *parent) {
    return std::make_unique<GlobalPttMonitorMac>(parent);
}

} // namespace MeetingUI::Platform
