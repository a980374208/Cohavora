// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/global_ptt_monitor.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <mutex>
#include <vector>

namespace MeetingUI::Platform {
namespace {

constexpr wchar_t kGlobalPttWindowClassName[] = L"CohavoraGlobalPttRawInputSink";
constexpr USHORT kHidUsagePageGeneric = 0x01;
constexpr USHORT kHidUsageGenericMouse = 0x02;
constexpr USHORT kHidUsageGenericKeyboard = 0x06;
constexpr int kHoldWatchdogIntervalMs = 50;

std::mutex g_rawInputRegistrationMutex;
std::vector<HWND> g_keyboardRawInputSinks;
std::vector<HWND> g_mouseRawInputSinks;

std::vector<HWND> &RawInputSinkListForUsage(USHORT usage) {
    return (usage == kHidUsageGenericMouse) ? g_mouseRawInputSinks : g_keyboardRawInputSinks;
}

bool AcquireProcessRawInputSink(USHORT usage, HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_rawInputRegistrationMutex);
    auto &sinks = RawInputSinkListForUsage(usage);
    sinks.erase(
        std::remove_if(sinks.begin(), sinks.end(), [](HWND h) { return !h || !IsWindow(h); }),
        sinks.end());
    if (std::find(sinks.begin(), sinks.end(), hwnd) != sinks.end()) {
        return true;
    }
    RAWINPUTDEVICE addDev{};
    addDev.usUsagePage = kHidUsagePageGeneric;
    addDev.usUsage = usage;
    addDev.dwFlags = RIDEV_INPUTSINK;
    addDev.hwndTarget = hwnd;
    if (!RegisterRawInputDevices(&addDev, 1, sizeof(addDev))) {
        return false;
    }
    sinks.push_back(hwnd);
    return true;
}

void ReleaseProcessRawInputSink(USHORT usage, HWND hwnd) {
    std::lock_guard<std::mutex> lock(g_rawInputRegistrationMutex);
    auto &sinks = RawInputSinkListForUsage(usage);
    sinks.erase(
        std::remove_if(
            sinks.begin(),
            sinks.end(),
            [hwnd](HWND h) { return h == hwnd || !h || !IsWindow(h); }),
        sinks.end());
    if (sinks.empty()) {
        RAWINPUTDEVICE removeDev{};
        removeDev.usUsagePage = kHidUsagePageGeneric;
        removeDev.usUsage = usage;
        removeDev.dwFlags = RIDEV_REMOVE;
        removeDev.hwndTarget = nullptr;
        RegisterRawInputDevices(&removeDev, 1, sizeof(removeDev));
        std::vector<HWND>{}.swap(sinks);
        return;
    }
    // Rebind process-wide RIDEV_INPUTSINK target to a remaining live listener so
    // destroying this instance's message window never breaks other active monitors.
    RAWINPUTDEVICE rebindDev{};
    rebindDev.usUsagePage = kHidUsagePageGeneric;
    rebindDev.usUsage = usage;
    rebindDev.dwFlags = RIDEV_INPUTSINK;
    rebindDev.hwndTarget = sinks.back();
    RegisterRawInputDevices(&rebindDev, 1, sizeof(rebindDev));
}

std::vector<HWND> SnapshotSiblingRawInputSinks(HWND currentHwnd) {
    std::lock_guard<std::mutex> lock(g_rawInputRegistrationMutex);
    std::vector<HWND> result;
    const auto collect = [&](const std::vector<HWND> &list) {
        for (HWND h : list) {
            if (h && h != currentHwnd && std::find(result.begin(), result.end(), h) == result.end()) {
                result.push_back(h);
            }
        }
    };
    collect(g_keyboardRawInputSinks);
    collect(g_mouseRawInputSinks);
    return result;
}

bool IsHeadlessQtPlatform() {
    if (!QCoreApplication::instance()) {
        return true;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    return platform.contains(QStringLiteral("offscreen")) ||
           platform.contains(QStringLiteral("minimal"));
}

uint32_t QtKeyToWinVk(int qtKey) {
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        return static_cast<uint32_t>('A' + (qtKey - Qt::Key_A));
    }
    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
        return static_cast<uint32_t>('0' + (qtKey - Qt::Key_0));
    }
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24) {
        return static_cast<uint32_t>(VK_F1 + (qtKey - Qt::Key_F1));
    }

    switch (qtKey) {
    case Qt::Key_Space:
        return VK_SPACE;
    case Qt::Key_Control:
        return VK_CONTROL;
    case Qt::Key_Shift:
        return VK_SHIFT;
    case Qt::Key_Alt:
        return VK_MENU;
    case Qt::Key_AltGr:
        return VK_RMENU;
    case Qt::Key_Meta:
    case Qt::Key_Super_L:
        return VK_LWIN;
    case Qt::Key_Super_R:
        return VK_RWIN;
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde:
        return VK_OEM_3;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        return VK_TAB;
    case Qt::Key_CapsLock:
        return VK_CAPITAL;
    case Qt::Key_Escape:
        return VK_ESCAPE;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return VK_RETURN;
    case Qt::Key_Backspace:
        return VK_BACK;
    case Qt::Key_Insert:
        return VK_INSERT;
    case Qt::Key_Delete:
        return VK_DELETE;
    case Qt::Key_Home:
        return VK_HOME;
    case Qt::Key_End:
        return VK_END;
    case Qt::Key_PageUp:
        return VK_PRIOR;
    case Qt::Key_PageDown:
        return VK_NEXT;
    case Qt::Key_Left:
        return VK_LEFT;
    case Qt::Key_Up:
        return VK_UP;
    case Qt::Key_Right:
        return VK_RIGHT;
    case Qt::Key_Down:
        return VK_DOWN;
    case Qt::Key_Minus:
    case Qt::Key_Underscore:
        return VK_OEM_MINUS;
    case Qt::Key_Equal:
    case Qt::Key_Plus:
        return VK_OEM_PLUS;
    case Qt::Key_BracketLeft:
    case Qt::Key_BraceLeft:
        return VK_OEM_4;
    case Qt::Key_BracketRight:
    case Qt::Key_BraceRight:
        return VK_OEM_6;
    case Qt::Key_Backslash:
    case Qt::Key_Bar:
        return VK_OEM_5;
    case Qt::Key_Semicolon:
    case Qt::Key_Colon:
        return VK_OEM_1;
    case Qt::Key_Apostrophe:
    case Qt::Key_QuoteDbl:
        return VK_OEM_7;
    case Qt::Key_Comma:
    case Qt::Key_Less:
        return VK_OEM_COMMA;
    case Qt::Key_Period:
    case Qt::Key_Greater:
        return VK_OEM_PERIOD;
    case Qt::Key_Slash:
    case Qt::Key_Question:
        return VK_OEM_2;
    case Qt::Key_NumLock:
        return VK_NUMLOCK;
    case Qt::Key_ScrollLock:
        return VK_SCROLL;
    case Qt::Key_Pause:
        return VK_PAUSE;
    default:
        return 0;
    }
}

uint32_t ResolveWinVirtualKey(const GlobalPttBinding &binding) {
    if (binding.mouseButton != 0) {
        return 0;
    }
    if (binding.nativeScanOrVk != 0) {
        return binding.nativeScanOrVk;
    }
    return QtKeyToWinVk(binding.qtKey);
}

bool IsSupportedWinMouseButton(int mouseButton) {
    return mouseButton == Qt::BackButton ||
           mouseButton == Qt::ForwardButton ||
           mouseButton == Qt::MiddleButton;
}

bool HasValidWinNativeBinding(const GlobalPttBinding &binding, uint32_t resolvedVk) {
    if (binding.mouseButton != 0) {
        return IsSupportedWinMouseButton(binding.mouseButton);
    }
    return resolvedVk != 0;
}

bool MatchesWinVirtualKey(USHORT rawVk, uint32_t targetVk) {
    if (targetVk == 0 || rawVk == 0xFF) {
        return false;
    }
    if (static_cast<uint32_t>(rawVk) == targetVk) {
        return true;
    }
    switch (targetVk) {
    case VK_CONTROL:
        return rawVk == VK_LCONTROL || rawVk == VK_RCONTROL;
    case VK_SHIFT:
        return rawVk == VK_LSHIFT || rawVk == VK_RSHIFT;
    case VK_MENU:
        return rawVk == VK_LMENU || rawVk == VK_RMENU;
    case VK_LWIN:
        return rawVk == VK_RWIN;
    default:
        return false;
    }
}

QString FormatBindingDisplay(const GlobalPttBinding &binding) {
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
        return QStringLiteral("Ctrl");
    case Qt::Key_Shift:
        return QStringLiteral("Shift");
    case Qt::Key_Alt:
        return QStringLiteral("Alt");
    case Qt::Key_AltGr:
        return QStringLiteral("AltGr");
    case Qt::Key_Meta:
    case Qt::Key_Super_L:
    case Qt::Key_Super_R:
        return QStringLiteral("Win");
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
    if (binding.nativeScanOrVk >= 'A' && binding.nativeScanOrVk <= 'Z') {
        return QString(QChar::fromLatin1(static_cast<char>(binding.nativeScanOrVk)));
    }
    if (binding.nativeScanOrVk != 0) {
        return QStringLiteral("VK 0x%1").arg(binding.nativeScanOrVk, 2, 16, QLatin1Char('0')).toUpper();
    }
    return QStringLiteral("V");
}

bool SameBinding(const GlobalPttBinding &a, const GlobalPttBinding &b) {
    return a.qtKey == b.qtKey &&
           a.nativeScanOrVk == b.nativeScanOrVk &&
           a.mouseButton == b.mouseButton;
}

class GlobalPttMonitorWin final : public GlobalPttMonitor {
public:
    explicit GlobalPttMonitorWin(QObject *parent = nullptr)
        : GlobalPttMonitor(parent)
        , resolvedVk_(ResolveWinVirtualKey(binding_))
        , capability_((IsHeadlessQtPlatform() || !HasValidWinNativeBinding(binding_, resolvedVk_))
                          ? GlobalPttCapability::WindowFocusedOnly
                          : GlobalPttCapability::GlobalNative) {
        watchdogTimer_.setInterval(kHoldWatchdogIntervalMs);
        connect(&watchdogTimer_, &QTimer::timeout, this, [this] {
            if (!pressed_) {
                watchdogTimer_.stop();
                return;
            }
            if (capability_ == GlobalPttCapability::GlobalNative && !isBindingPhysicallyDown()) {
                setPressedState(false, /*emitSignal=*/true);
            }
        });
    }

    ~GlobalPttMonitorWin() override {
        watchdogTimer_.stop();
        teardownRawInputSink();
        pressed_ = false;
    }

    void setBinding(const GlobalPttBinding &binding) override {
        if (SameBinding(binding_, binding)) {
            return;
        }
        if (pressed_) {
            setPressedState(false, /*emitSignal=*/true);
        }
        binding_ = binding;
        resolvedVk_ = ResolveWinVirtualKey(binding_);
        const bool validNative = !IsHeadlessQtPlatform() &&
            HasValidWinNativeBinding(binding_, resolvedVk_);
        if (!enabled_) {
            updateCapability(validNative
                                 ? GlobalPttCapability::GlobalNative
                                 : GlobalPttCapability::WindowFocusedOnly);
            return;
        }
        if (validNative && ensureMessageWindow() && updateRawInputRegistration()) {
            updateCapability(GlobalPttCapability::GlobalNative);
        } else {
            teardownRawInputSink();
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
                setPressedState(false, /*emitSignal=*/true);
            }
            watchdogTimer_.stop();
            teardownRawInputSink();
            return;
        }

        if (IsHeadlessQtPlatform() || !HasValidWinNativeBinding(binding_, resolvedVk_)) {
            teardownRawInputSink();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
            return;
        }

        if (ensureMessageWindow() && updateRawInputRegistration()) {
            updateCapability(GlobalPttCapability::GlobalNative);
        } else {
            teardownRawInputSink();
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
        return FormatBindingDisplay(binding_);
    }

    void notifyFocusedKeyTransition(int qtKey, bool pressed) override {
        if (!enabled_ || capability_ != GlobalPttCapability::WindowFocusedOnly) {
            return;
        }
        if (binding_.mouseButton == 0 && qtKey != 0 && qtKey == binding_.qtKey) {
            setPressedState(pressed, /*emitSignal=*/true);
        }
    }

private:
    static ATOM ensureWindowClassRegistered() {
        static ATOM atom = 0;
        if (atom != 0) {
            return atom;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kGlobalPttWindowClassName;
        wc.lpfnWndProc = &GlobalPttMonitorWin::wndProc;
        atom = RegisterClassExW(&wc);
        if (atom == 0 && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            WNDCLASSEXW existing{};
            existing.cbSize = sizeof(existing);
            if (GetClassInfoExW(wc.hInstance, kGlobalPttWindowClassName, &existing)) {
                atom = 1;
            }
        }
        return atom;
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        if (msg == WM_INPUT) {
            const auto rawHandle = reinterpret_cast<HRAWINPUT>(lParam);
            auto *self = reinterpret_cast<GlobalPttMonitorWin *>(
                GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (self) {
                self->handleRawInput(rawHandle);
            }
            const DWORD curThreadId = GetCurrentThreadId();
            for (HWND sibling : SnapshotSiblingRawInputSinks(hwnd)) {
                if (IsWindow(sibling) && GetWindowThreadProcessId(sibling, nullptr) == curThreadId) {
                    auto *other = reinterpret_cast<GlobalPttMonitorWin *>(
                        GetWindowLongPtrW(sibling, GWLP_USERDATA));
                    if (other) {
                        other->handleRawInput(rawHandle);
                    }
                }
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    bool ensureMessageWindow() {
        if (hwnd_ && IsWindow(hwnd_)) {
            return true;
        }
        hwnd_ = nullptr;
        if (ensureWindowClassRegistered() == 0) {
            return false;
        }
        hwnd_ = CreateWindowExW(
            0,
            kGlobalPttWindowClassName,
            L"",
            0,
            0,
            0,
            0,
            0,
            HWND_MESSAGE,
            nullptr,
            GetModuleHandleW(nullptr),
            this);
        return hwnd_ != nullptr;
    }

    bool updateRawInputRegistration() {
        if (!hwnd_ || !IsWindow(hwnd_)) {
            return false;
        }
        const bool wantMouse = (binding_.mouseButton != 0);
        const bool wantKeyboard = !wantMouse;

        if (!wantKeyboard && registeredKeyboard_) {
            ReleaseProcessRawInputSink(kHidUsageGenericKeyboard, hwnd_);
            registeredKeyboard_ = false;
        }
        if (!wantMouse && registeredMouse_) {
            ReleaseProcessRawInputSink(kHidUsageGenericMouse, hwnd_);
            registeredMouse_ = false;
        }

        if (wantKeyboard && !registeredKeyboard_) {
            if (!AcquireProcessRawInputSink(kHidUsageGenericKeyboard, hwnd_)) {
                return false;
            }
            registeredKeyboard_ = true;
        }
        if (wantMouse && !registeredMouse_) {
            if (!AcquireProcessRawInputSink(kHidUsageGenericMouse, hwnd_)) {
                return false;
            }
            registeredMouse_ = true;
        }
        return true;
    }

    void teardownRawInputSink() {
        if (registeredKeyboard_) {
            ReleaseProcessRawInputSink(kHidUsageGenericKeyboard, hwnd_);
            registeredKeyboard_ = false;
        }
        if (registeredMouse_) {
            ReleaseProcessRawInputSink(kHidUsageGenericMouse, hwnd_);
            registeredMouse_ = false;
        }
        if (hwnd_) {
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    void handleRawInput(HRAWINPUT rawHandle) {
        if (!enabled_ || !rawHandle) {
            return;
        }
        alignas(RAWINPUT) BYTE stackBuffer[128]{};
        UINT size = sizeof(stackBuffer);
        const UINT written = GetRawInputData(
            rawHandle,
            RID_INPUT,
            stackBuffer,
            &size,
            sizeof(RAWINPUTHEADER));
        if (written == static_cast<UINT>(-1) || written < sizeof(RAWINPUTHEADER)) {
            return;
        }

        const auto *raw = reinterpret_cast<const RAWINPUT *>(stackBuffer);
        if (raw->header.dwType == RIM_TYPEKEYBOARD && binding_.mouseButton == 0) {
            const RAWKEYBOARD &kb = raw->data.keyboard;
            if (!MatchesWinVirtualKey(kb.VKey, resolvedVk_)) {
                return;
            }
            const bool isBreak = (kb.Flags & RI_KEY_BREAK) != 0;
            setPressedState(!isBreak, /*emitSignal=*/true);
        } else if (raw->header.dwType == RIM_TYPEMOUSE && binding_.mouseButton != 0) {
            const USHORT flags = raw->data.mouse.usButtonFlags;
            if (binding_.mouseButton == Qt::BackButton) {
                if ((flags & RI_MOUSE_BUTTON_4_DOWN) != 0) {
                    setPressedState(true, /*emitSignal=*/true);
                }
                if ((flags & RI_MOUSE_BUTTON_4_UP) != 0) {
                    setPressedState(false, /*emitSignal=*/true);
                }
            } else if (binding_.mouseButton == Qt::ForwardButton) {
                if ((flags & RI_MOUSE_BUTTON_5_DOWN) != 0) {
                    setPressedState(true, /*emitSignal=*/true);
                }
                if ((flags & RI_MOUSE_BUTTON_5_UP) != 0) {
                    setPressedState(false, /*emitSignal=*/true);
                }
            } else if (binding_.mouseButton == Qt::MiddleButton) {
                if ((flags & RI_MOUSE_MIDDLE_BUTTON_DOWN) != 0) {
                    setPressedState(true, /*emitSignal=*/true);
                }
                if ((flags & RI_MOUSE_MIDDLE_BUTTON_UP) != 0) {
                    setPressedState(false, /*emitSignal=*/true);
                }
            }
        }
    }

    bool isBindingPhysicallyDown() const {
        if (binding_.mouseButton != 0) {
            int mouseVk = 0;
            if (binding_.mouseButton == Qt::BackButton) {
                mouseVk = VK_XBUTTON1;
            } else if (binding_.mouseButton == Qt::ForwardButton) {
                mouseVk = VK_XBUTTON2;
            } else if (binding_.mouseButton == Qt::MiddleButton) {
                mouseVk = VK_MBUTTON;
            }
            return mouseVk != 0 && (GetAsyncKeyState(mouseVk) & 0x8000) != 0;
        }
        if (resolvedVk_ == 0) {
            return false;
        }
        if ((GetAsyncKeyState(static_cast<int>(resolvedVk_)) & 0x8000) != 0) {
            return true;
        }
        if (resolvedVk_ == VK_LWIN && (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0) {
            return true;
        }
        return false;
    }

    void setPressedState(bool nextPressed, bool emitSignal) {
        if (pressed_ == nextPressed) {
            return;
        }
        pressed_ = nextPressed;
        if (pressed_) {
            if (capability_ == GlobalPttCapability::GlobalNative) {
                watchdogTimer_.start();
            }
        } else {
            watchdogTimer_.stop();
        }
        if (emitSignal) {
            if (pressed_) {
                emit pttPressed();
            } else {
                emit pttReleased();
            }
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
    uint32_t resolvedVk_ = 0;
    GlobalPttCapability capability_ = GlobalPttCapability::GlobalNative;
    HWND hwnd_ = nullptr;
    QTimer watchdogTimer_;
    bool enabled_ = false;
    bool pressed_ = false;
    bool registeredKeyboard_ = false;
    bool registeredMouse_ = false;
};

} // namespace

std::unique_ptr<GlobalPttMonitor> GlobalPttMonitor::create(QObject *parent) {
    return std::make_unique<GlobalPttMonitorWin>(parent);
}

} // namespace MeetingUI::Platform
