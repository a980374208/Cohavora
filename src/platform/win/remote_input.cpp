// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "remote_input.h"
#include "src/core/remote_control/input_arbitration.h"
#include "src/core/remote_control/usb_hid_keymap.h"
#include "src/core/remote_control/win_key_policy.h"
#include <windows.h>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

namespace livekit::remote_control {
namespace {
constexpr ULONG_PTR InputMarker = 0x434f4852;
constexpr unsigned MouseToken(int button) { return 0x10000u + button; }
unsigned KeyToken(DWORD scan, DWORD flags) { return (scan & 0xff) | ((flags & LLKHF_EXTENDED) ? 0x100 : 0); }
bool InteractiveDesktop() {
    const auto input = OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);
    if (!input) return false;
    std::array<wchar_t,256> name{}, own{};
    DWORD length = 0;
    const bool okay = GetUserObjectInformationW(input,UOI_NAME,name.data(),sizeof(name),&length) &&
        GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,
            own.data(),sizeof(own),&length) && std::wstring_view(name.data()) == own.data();
    CloseDesktop(input);
    return okay;
}
DWORD ButtonFlag(int code, bool down) {
    if (code == 1) return down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    if (code == 2) return down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
    return down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
}
class WindowsInput final : public InputBackend {
public:
    WindowsInput() = default;
    ~WindowsInput() override { stop(); quitting_ = true; wake(); if (worker_.joinable()) worker_.join(); }
    bool start(const ScreenBinding& binding, std::shared_ptr<Lease> lease) override {
        std::lock_guard lock(mutex_);
        if (!lease || (worker_.joinable() && !threadAlive_.load()) || !keys_.empty() || !buttons_.empty() ||
            (lease_ && lease_->valid)) return false;
        binding_ = binding; lease_ = std::move(lease); queue_.clear();
        arbitration_.reset();
        winFilter_.reset();
        sessionReady_ = false;
        ++activeSessionId_;
        lastMouseMoveNotifyMs_.store(0, std::memory_order_relaxed);
        deferredMouseMoveMs_.store(0, std::memory_order_relaxed);
        updateFastThrottleLocked();
        // Start the native owner only after explicit consent and Ready. The
        // owner installs both hooks before draining any queued input.
        if (!worker_.joinable()) {
            threadAlive_ = true;
            try { worker_ = std::thread([this] { run(); }); }
            catch (...) {
                threadAlive_ = false;
                lease_->valid = false;
                return false;
            }
        }
        wake();
        return true;
    }
    bool submit(const Input& input, uint64_t inputEpoch) override {
        std::lock_guard lock(mutex_);
        if (!lease_ || !lease_->permits(NowMs()) || !input.valid()) return false;
        if (!arbitration_.accepts(inputEpoch)) return true; // Paused/stale input is discarded, never replayed.
        // Consecutive motion can be superseded, never cross a button/key edge.
        if (input.kind == InputKind::Move && !queue_.empty() && queue_.back().input.kind == InputKind::Move)
            queue_.back() = {input,inputEpoch};
        else if (queue_.size() < 64) queue_.push_back({input,inputEpoch});
        else { lease_->valid = false; queue_.clear(); return false; }
        wake();
        return true;
    }
    void pause(bool value) override {
        std::lock_guard lock(mutex_);
        arbitration_.pause(value);
        winFilter_.reset();
        updateFastThrottleLocked();
        queue_.clear();
        wake();
    }
    InputStatus status() override { std::lock_guard lock(mutex_); return arbitration_.status(); }
    void stop() override {
        std::lock_guard lock(mutex_);
        if (lease_) lease_->valid = false;
        winFilter_.reset();
        queue_.clear();
        wake();
    }
private:
    static thread_local WindowsInput* owner_;
    void wake() { const auto id = threadId_.load(); if (id) PostThreadMessageW(id,WM_APP,0,0); }
    static LRESULT CALLBACK MouseHook(int code, WPARAM w, LPARAM l) {
        if (code >= 0 && owner_) {
            const auto& event = *reinterpret_cast<MSLLHOOKSTRUCT*>(l);
            if (!(event.flags & LLMHF_INJECTED) || event.dwExtraInfo != InputMarker) {
                int button = 0; bool down = false;
                switch (w) {
                case WM_LBUTTONDOWN: down = true; [[fallthrough]];
                case WM_LBUTTONUP: button = 1; break;
                case WM_RBUTTONDOWN: down = true; [[fallthrough]];
                case WM_RBUTTONUP: button = 2; break;
                case WM_MBUTTONDOWN: down = true; [[fallthrough]];
                case WM_MBUTTONUP: button = 3; break;
                case WM_XBUTTONDOWN: down = true; [[fallthrough]];
                case WM_XBUTTONUP: button = HIWORD(event.mouseData) == XBUTTON1 ? 4 : 5; break;
                default: break;
                }
                owner_->localActivity(button ? MouseToken(button) : 0,down);
            }
        }
        return CallNextHookEx(nullptr,code,w,l);
    }
    static LRESULT CALLBACK KeyHook(int code, WPARAM w, LPARAM l) {
        if (code >= 0 && owner_) {
            const auto& event = *reinterpret_cast<KBDLLHOOKSTRUCT*>(l);
            if (!(event.flags & LLKHF_INJECTED) || event.dwExtraInfo != InputMarker) {
                const auto token = KeyToken(event.scanCode,event.flags);
                owner_->localActivity(token ? token : 0x20000u + event.vkCode,!(event.flags & LLKHF_UP));
            }
        }
        return CallNextHookEx(nullptr,code,w,l);
    }
    void updateFastThrottleLocked() {
        fastThrottleEligible_.store(
            arbitration_.status().paused && keys_.empty() && buttons_.empty(),
            std::memory_order_release);
    }
    void localActivity(unsigned token, bool down) {
        const uint64_t now = NowMs();
        if (token == 0 && fastThrottleEligible_.load(std::memory_order_acquire)) {
            const uint64_t last = lastMouseMoveNotifyMs_.load(std::memory_order_relaxed);
            if (now >= last && (now - last) < 50) {
                deferredMouseMoveMs_.store(now, std::memory_order_release);
                return;
            }
        }
        std::lock_guard lock(mutex_);
        arbitration_.localActivity(now,token,down);
        if (token == 0) {
            lastMouseMoveNotifyMs_.store(now, std::memory_order_relaxed);
            deferredMouseMoveMs_.store(0, std::memory_order_relaxed);
        }
        queue_.clear();
        // Preserve an explicit local emergency exit after ordinary activity
        // changes from revocation to temporary priority.
        if (token == 0x58 && down &&
            (arbitration_.locallyHeld(0x1d) || arbitration_.locallyHeld(0x11d)) &&
            (arbitration_.locallyHeld(0x38) || arbitration_.locallyHeld(0x138))) {
            if (lease_) lease_->valid = false;
        }
        release(); // Release remote modifiers before forwarding the local event.
        winFilter_.reset();
        updateFastThrottleLocked();
        wake();
    }
    enum class ExecuteOutcome : uint8_t {
        Applied = 0,
        BlockedByPolicy = 1,
        SystemFailed = 2,
    };
    ExecuteOutcome execute(const Input& value) {
        int keyCode = value.code;
        bool keyExtended = value.extended;
        if (value.kind == InputKind::Key && value.keyEncoding == NativeKeyEncoding::UsbHid) {
            const auto mapped = UsbHidToWinSet1(static_cast<uint16_t>(value.code));
            if (!mapped.valid()) return ExecuteOutcome::SystemFailed;
            keyCode = mapped.scan_code;
            keyExtended = mapped.extended;
        }
        INPUT input[2]{};
        UINT count = 0;
        FilteredKeySequence keySeq{};
        if (value.kind == InputKind::Key) {
            keySeq = winFilter_.filter(static_cast<uint8_t>(keyCode), keyExtended, value.down);
            if (keySeq.action == KeyPolicyAction::BlockByPolicy) {
                return ExecuteOutcome::BlockedByPolicy;
            }
            for (uint8_t i = 0; i < keySeq.count; ++i) {
                const auto &step = keySeq.steps[i];
                if (!step.down && !keys_.contains({step.scan_code, step.extended})) {
                    continue;
                }
                input[count].type = INPUT_KEYBOARD;
                input[count].ki.wScan = WORD(step.scan_code);
                input[count].ki.dwFlags = KEYEVENTF_SCANCODE | (step.extended ? KEYEVENTF_EXTENDEDKEY : 0) |
                    (step.down ? 0 : KEYEVENTF_KEYUP);
                input[count].ki.dwExtraInfo = InputMarker;
                ++count;
            }
            if (count == 0) {
                return ExecuteOutcome::Applied;
            }
        } else {
            if (value.kind == InputKind::Button && !value.down && !buttons_.contains(value.code)) {
                return ExecuteOutcome::Applied;
            }
            const auto point = MapAbsolute(value.x,value.y,binding_,
                GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),
                GetSystemMetrics(SM_CXVIRTUALSCREEN),GetSystemMetrics(SM_CYVIRTUALSCREEN));
            if (!point) return ExecuteOutcome::SystemFailed;
            count = 1;
            input[0].type = INPUT_MOUSE;
            input[0].mi.dx = point->x; input[0].mi.dy = point->y;
            input[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
            input[0].mi.dwExtraInfo = InputMarker;
            if (value.kind != InputKind::Move) {
                count = 2; input[1].type = INPUT_MOUSE; input[1].mi.dwExtraInfo = InputMarker;
                input[1].mi.dwFlags = value.kind == InputKind::Button
                    ? ButtonFlag(value.code,value.down) : MOUSEEVENTF_WHEEL;
                if (value.kind == InputKind::Wheel) input[1].mi.mouseData = DWORD(value.code);
            }
        }
        const uint64_t now = NowMs();
        if (lastDesktopCheckMs_ == 0 || now < lastDesktopCheckMs_ || (now - lastDesktopCheckMs_) >= 20) {
            if (!InteractiveDesktop()) return ExecuteOutcome::SystemFailed;
            lastDesktopCheckMs_ = now;
        }
        const UINT sent = SendInput(count,input,sizeof(INPUT));
        if (value.kind == InputKind::Key) {
            if (sent != count) return ExecuteOutcome::SystemFailed;
            for (UINT i = 0; i < count; ++i) {
                const int sc = int(input[i].ki.wScan);
                const bool ext = (input[i].ki.dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
                const bool isDown = (input[i].ki.dwFlags & KEYEVENTF_KEYUP) == 0;
                if (isDown) keys_.insert({sc, ext}); else keys_.erase({sc, ext});
            }
            updateFastThrottleLocked();
            return ExecuteOutcome::Applied;
        }
        if (value.kind == InputKind::Button) {
            if (sent != 2) return ExecuteOutcome::SystemFailed;
            if (value.down) buttons_.insert(value.code); else buttons_.erase(value.code);
            updateFastThrottleLocked();
            return ExecuteOutcome::Applied;
        }
        return sent == count ? ExecuteOutcome::Applied : ExecuteOutcome::SystemFailed;
    }
    void release() {
        if (releasing_) return;
        releasing_ = true;
        winFilter_.reset();
        // Retry failed releases while alive; never grant another controller
        // while an earlier injection has an unconfirmed release.
        for (auto it = keys_.begin(); it != keys_.end();) {
            if (arbitration_.locallyHeld(unsigned(it->first) | (it->second ? 0x100u : 0))) { ++it; continue; }
            INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = WORD(it->first);
            i.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP | (it->second ? KEYEVENTF_EXTENDEDKEY : 0);
            i.ki.dwExtraInfo = InputMarker;
            if (SendInput(1,&i,sizeof(i)) == 1) it = keys_.erase(it); else ++it;
        }
        for (auto it = buttons_.begin(); it != buttons_.end();) {
            if (arbitration_.locallyHeld(MouseToken(*it))) { ++it; continue; }
            INPUT i{}; i.type = INPUT_MOUSE; i.mi.dwFlags = ButtonFlag(*it,false); i.mi.dwExtraInfo = InputMarker;
            if (SendInput(1,&i,sizeof(i)) == 1) it = buttons_.erase(it); else ++it;
        }
        releasing_ = false;
        updateFastThrottleLocked();
    }
    void run() {
        owner_ = this;
        HHOOK mouse = nullptr;
        HHOOK key = nullptr;
        uint64_t hookedSessionId = 0;
        const auto uninstallHooks = [&]() noexcept {
            if (mouse) { UnhookWindowsHookEx(mouse); mouse = nullptr; }
            if (key) { UnhookWindowsHookEx(key); key = nullptr; }
            hookedSessionId = 0;
        };
        const auto cleanup = [&]() noexcept {
            try {
                std::lock_guard lock(mutex_);
                sessionReady_ = false;
                release();
                updateFastThrottleLocked();
            } catch (...) {
            }
            uninstallHooks();
            threadAlive_ = false;
            owner_ = nullptr;
            threadId_ = 0;
        };
        try {
            MSG initial;
            PeekMessageW(&initial,nullptr,0,0,PM_NOREMOVE);
            threadId_ = GetCurrentThreadId();
            // Work in physical coordinates regardless of the calling Qt thread's
            // DPI context. This does not change the process-wide DPI policy.
            const auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            if (!dpi) {
                std::lock_guard lock(mutex_);
                if (lease_) lease_->valid = false;
                queue_.clear();
                cleanup();
                return;
            }
            while (!quitting_) {
                MSG msg;
                while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
                if (quitting_) break;

                bool needInstall = false;
                bool needUninstall = false;
                uint64_t targetSessionId = 0;
                {
                    std::lock_guard lock(mutex_);
                    const bool leaseValid = lease_ && lease_->valid;
                    const bool wantHooks = leaseValid || !keys_.empty() || !buttons_.empty();
                    if (!wantHooks && (mouse || key)) {
                        sessionReady_ = false;
                        needUninstall = true;
                    } else if (leaseValid && (!mouse || !key || hookedSessionId != activeSessionId_)) {
                        sessionReady_ = false;
                        needInstall = true;
                        targetSessionId = activeSessionId_;
                    }
                }

                if (needUninstall) {
                    uninstallHooks();
                    continue;
                }
                if (needInstall) {
                    uninstallHooks();
                    const bool desktopOk = InteractiveDesktop();
                    if (desktopOk) {
                        mouse = SetWindowsHookExW(WH_MOUSE_LL,MouseHook,GetModuleHandleW(nullptr),0);
                        key = SetWindowsHookExW(WH_KEYBOARD_LL,KeyHook,GetModuleHandleW(nullptr),0);
                    }
                    const bool installedOk = desktopOk && mouse && key && InteractiveDesktop();
                    if (!installedOk) {
                        uninstallHooks();
                        std::lock_guard lock(mutex_);
                        if (lease_ && activeSessionId_ == targetSessionId) lease_->valid = false;
                        queue_.clear();
                        sessionReady_ = false;
                    } else {
                        std::lock_guard lock(mutex_);
                        if (lease_ && lease_->valid && activeSessionId_ == targetSessionId) {
                            // Account for a local key/button held before the hooks were installed.
                            // Only physical state is retained, never text or an input history.
                            for (unsigned vk = 8; vk < 256; ++vk) if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU &&
                                (GetAsyncKeyState(int(vk)) & 0x8000)) {
                                const auto scan = MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
                                arbitration_.localActivity(NowMs(),scan ? (scan & 0xff) | ((scan & 0xff00) ? 0x100 : 0)
                                    : 0x20000u + vk,true);
                            }
                            const int mouseKeys[] = {VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2};
                            for (int i = 0; i < 5; ++i) if (GetAsyncKeyState(mouseKeys[i]) & 0x8000)
                                arbitration_.localActivity(NowMs(),MouseToken(i+1),true);
                            lastDesktopCheckMs_ = NowMs();
                            hookedSessionId = targetSessionId;
                            sessionReady_ = true;
                            updateFastThrottleLocked();
                        } else {
                            sessionReady_ = false;
                        }
                    }
                    continue;
                }

                DWORD waitMs = INFINITE;
                {
                    std::lock_guard lock(mutex_);
                    const uint64_t now = NowMs();
                    if (lease_ && lease_->valid) {
                        if (!lease_->permits(now)) {
                            lease_->valid = false;
                        } else if (lastDesktopCheckMs_ == 0 || now < lastDesktopCheckMs_ ||
                                   (now - lastDesktopCheckMs_) >= 50) {
                            if (!InteractiveDesktop()) lease_->valid = false;
                            else lastDesktopCheckMs_ = now;
                        }
                    }
                    if (!lease_ || !lease_->valid) {
                        sessionReady_ = false;
                        queue_.clear();
                        release();
                        updateFastThrottleLocked();
                        if (!keys_.empty() || !buttons_.empty()) {
                            waitMs = 50;
                        } else if (mouse || key) {
                            waitMs = 0;
                        } else {
                            waitMs = INFINITE;
                        }
                    } else if (sessionReady_) {
                        const uint64_t deferredMove = deferredMouseMoveMs_.exchange(0, std::memory_order_acq_rel);
                        if (deferredMove != 0) {
                            arbitration_.localActivity(deferredMove, 0, false);
                        }
                        if (arbitration_.status().paused) { queue_.clear(); release(); }
                        arbitration_.poll(now,keys_.empty() && buttons_.empty());
                        if (!queue_.empty()) {
                            const auto value = queue_.front(); queue_.pop_front();
                            if (arbitration_.accepts(value.epoch) &&
                                execute(value.input) == ExecuteOutcome::SystemFailed) {
                                lease_->valid = false; queue_.clear(); release(); sessionReady_ = false;
                            }
                        }
                        updateFastThrottleLocked();
                        if (!lease_->valid) {
                            waitMs = 0;
                        } else if (!queue_.empty() && !arbitration_.status().paused) {
                            waitMs = 0;
                        } else {
                            waitMs = 50;
                        }
                    }
                }
                if (quitting_) break;
                MsgWaitForMultipleObjects(0,nullptr,FALSE,waitMs,QS_ALLINPUT);
            }
        } catch (...) {
            try {
                std::lock_guard lock(mutex_);
                if (lease_) lease_->valid = false;
                queue_.clear();
                sessionReady_ = false;
            } catch (...) {
            }
        }
        cleanup();
    }
    // SendInput can re-enter a native hook on this owner thread.
    std::recursive_mutex mutex_;
    struct PendingInput { Input input; uint64_t epoch; };
    std::deque<PendingInput> queue_;
    InputArbitration arbitration_;
    WinSystemKeyFilter winFilter_;
    bool releasing_ = false;
    bool sessionReady_ = false;
    uint64_t activeSessionId_ = 0;
    uint64_t lastDesktopCheckMs_ = 0;
    std::set<std::pair<int,bool>> keys_;
    std::set<int> buttons_;
    ScreenBinding binding_;
    std::shared_ptr<Lease> lease_;
    std::atomic<bool> threadAlive_{false}, quitting_{false}, fastThrottleEligible_{false};
    std::atomic<uint64_t> lastMouseMoveNotifyMs_{0}, deferredMouseMoveMs_{0};
    std::atomic<DWORD> threadId_{0};
    std::thread worker_;
};
thread_local WindowsInput* WindowsInput::owner_ = nullptr;
} // namespace
std::shared_ptr<InputBackend> CreateWindowsInputBackend() { return std::make_shared<WindowsInput>(); }
} // namespace livekit::remote_control
