// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "desktop_capture.h"
#include "d3d11_nv12_frame_buffer.h"
#include "screen_display_identity.h"
#include "../core/screen_share/screen_share_static_frame_policy.h"
#include <limits>

#include "modules/desktop_capture/desktop_capturer.h"
#include "modules/desktop_capture/desktop_capture_options.h"
#include "modules/desktop_capture/desktop_frame.h"
#include "modules/desktop_capture/win/screen_capture_utils.h"
#include "modules/desktop_capture/win/wgc_capturer_win.h"
#include "modules/desktop_capture/win/screen_capturer_win_directx.h"
#include "screen_capture_fallback.h"
#include "libyuv/convert.h"
#include "libyuv/convert_from_argb.h"
#include "libyuv/scale.h"
#include <windows.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <objbase.h>
#include "wgc_window_capture.h"
#include <roapi.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "runtimeobject.lib")
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <mutex>
#include <thread>

namespace livekit {
namespace {
using namespace std::chrono_literals;
std::atomic<std::uint32_t> observed_backend{0};
std::atomic<std::uint64_t> observed_frames{0};
std::atomic<std::uint64_t> delivered_native{0}, delivered_cpu{0}, forced_cpu_fallbacks{0};
enum class CaptureFailure {
    None, SourceUnavailable, WindowClosed, FrameTimeout, BackendPermanent,
    InvalidFrame, UnsupportedQuality, Conversion, Scaling, WorkerException,
    ConversionException
};
enum class BindingFailure { None, InvalidBinding, MonitorUnavailable, MonitorInvalid,
    ScreenUnavailable, DeviceChanged, EmptyGeometry, GeometryChanged };
std::atomic<std::uint64_t> observed_failures{0}, observed_binding_failures{0};
std::atomic<CaptureFailure> observed_failure{CaptureFailure::None};
std::atomic<BindingFailure> observed_binding_failure{BindingFailure::None};

const char* FailureName(CaptureFailure failure) {
    switch (failure) {
    case CaptureFailure::None: return "none";
    case CaptureFailure::SourceUnavailable: return "source_unavailable";
    case CaptureFailure::WindowClosed: return "window_closed";
    case CaptureFailure::FrameTimeout: return "window_frame_timeout";
    case CaptureFailure::BackendPermanent: return "backend_permanent";
    case CaptureFailure::InvalidFrame: return "invalid_frame";
    case CaptureFailure::UnsupportedQuality: return "unsupported_quality";
    case CaptureFailure::Conversion: return "conversion_failed";
    case CaptureFailure::Scaling: return "scaling_failed";
    case CaptureFailure::WorkerException: return "capture_worker_exception";
    case CaptureFailure::ConversionException: return "conversion_worker_exception";
    }
    return "unknown";
}
const char* FailureName(BindingFailure failure) {
    switch (failure) {
    case BindingFailure::None: return "none";
    case BindingFailure::InvalidBinding: return "invalid_binding";
    case BindingFailure::MonitorUnavailable: return "monitor_unavailable";
    case BindingFailure::MonitorInvalid: return "monitor_invalid";
    case BindingFailure::ScreenUnavailable: return "screen_unavailable";
    case BindingFailure::DeviceChanged: return "device_changed";
    case BindingFailure::EmptyGeometry: return "empty_geometry";
    case BindingFailure::GeometryChanged: return "geometry_changed";
    }
    return "unknown";
}
ScreenBindingStatus RejectBinding(BindingFailure failure) {
    observed_binding_failure.store(failure, std::memory_order_relaxed);
    observed_binding_failures.fetch_add(1, std::memory_order_release);
    return failure == BindingFailure::GeometryChanged
        ? ScreenBindingStatus::GeometryChanged : ScreenBindingStatus::Unavailable;
}

std::optional<std::wstring> DecodeSelectedDisplayName(const std::string& utf8) {
    if (utf8.empty() || utf8.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return std::nullopt;
    const int bytes = static_cast<int>(utf8.size());
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), bytes, nullptr, 0);
    if (length <= 0) return std::nullopt;
    std::wstring name(static_cast<std::size_t>(length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), bytes, name.data(), length) != length ||
        name.find(L'\0') != std::wstring::npos) return std::nullopt;
    return name;
}

std::optional<screen_display_identity::Display> ReadDisplayIdentity(intptr_t index) {
    if (index < 0 || static_cast<std::uint64_t>(index) > std::numeric_limits<DWORD>::max()) return std::nullopt;
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return std::nullopt;
    DISPLAY_DEVICEW root{};
    root.cb = sizeof(root);
    if (!EnumDisplayDevicesW(nullptr, static_cast<DWORD>(index), &root, 0)) return std::nullopt;
    screen_display_identity::Display result;
    result.index = index;
    result.session = session;
    result.active = (root.StateFlags & DISPLAY_DEVICE_ACTIVE) != 0;
    result.remote = (root.StateFlags & DISPLAY_DEVICE_REMOTE) != 0;
    result.name = root.DeviceName;
    result.root_key = root.DeviceKey;
    if (!result.root_key.empty()) return result;
    if (!result.remote) return std::nullopt;
    // Query the current process session, not a console/RDP heuristic. No
    // persistent module or user/monitor identifiers are exported to logs.
    const auto module = LoadLibraryExW(L"wtsapi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return std::nullopt;
    const auto query = reinterpret_cast<decltype(&WTSQuerySessionInformationW)>(
        GetProcAddress(module, "WTSQuerySessionInformationW"));
    const auto release = reinterpret_cast<decltype(&WTSFreeMemory)>(
        GetProcAddress(module, "WTSFreeMemory"));
    LPWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (query && release && query(WTS_CURRENT_SERVER_HANDLE, session,
            WTSClientProtocolType, &buffer, &bytes)) {
        result.rdp = buffer && bytes >= sizeof(USHORT) && *reinterpret_cast<USHORT*>(buffer) == 2;
    }
    if (buffer && release) release(buffer);
    FreeLibrary(module);
    if (!result.rdp) return std::nullopt;
    bool enumerationEnded = false;
    for (DWORD childIndex = 0; childIndex < 64; ++childIndex) {
        DISPLAY_DEVICEW child{};
        child.cb = sizeof(child);
        SetLastError(ERROR_SUCCESS);
        if (!EnumDisplayDevicesW(root.DeviceName, childIndex, &child, 0)) {
            if (GetLastError() != ERROR_SUCCESS) return std::nullopt;
            // The API does not promise an error for every failed enumeration;
            // false/error-zero cannot distinguish silent failure from exhaustion.
            enumerationEnded = true;
            break;
        }
        result.children.push_back({(child.StateFlags & DISPLAY_DEVICE_ACTIVE) != 0,
            child.DeviceName, child.DeviceKey, child.DeviceID});
    }
    if (!enumerationEnded) return std::nullopt;
    return result;
}

std::optional<screen_display_identity::Observation> ObserveDisplayIdentity(intptr_t index) {
    return screen_display_identity::Observe(
        [index] { return ReadDisplayIdentity(index); },
        [](intptr_t source, const std::wstring& actualRootKey)
                -> std::optional<screen_display_identity::Geometry> {
            HMONITOR monitor = nullptr;
            if (!webrtc::GetHmonitorFromDeviceIndex(source, &monitor) || !monitor ||
                !webrtc::IsMonitorValid(monitor)) return std::nullopt;
            // Child identity has already been verified; this API compares the
            // optional key against root.DeviceKey, including its actual empty value.
            const auto rect = webrtc::GetScreenRect(source, actualRootKey);
            if (rect.is_empty()) return std::nullopt;
            return screen_display_identity::Geometry{rect.left(), rect.top(), rect.width(), rect.height()};
        });
}

webrtc::DesktopCaptureOptions Options(bool allow_wgc_window = false) {
    auto options = webrtc::DesktopCaptureOptions::CreateDefault();
    // A session shutdown may wait for the worker; never enumerate or send
    // synchronous window messages back into this process's waiting Qt thread.
    options.set_enumerate_current_process_windows(false);
    options.set_allow_cropping_window_capturer(false);
    options.set_allow_directx_capturer(false);
    options.set_allow_wgc_screen_capturer(false);
    // Enumeration and unsupported capture use GDI. Window WGC is owned below.
    options.set_allow_wgc_window_capturer(allow_wgc_window);
    options.set_wgc_require_border(true);
    options.set_disable_effects(false);
    options.set_prefer_cursor_embedded(true);
    return options;
}

auto MakeCapturer(DesktopSourceKind kind, bool allow_wgc_window = false) {
    return kind == DesktopSourceKind::Screen
        ? webrtc::DesktopCapturer::CreateScreenCapturer(Options())
        : webrtc::DesktopCapturer::CreateWindowCapturer(Options(allow_wgc_window));
}

bool EqualsIgnoreCaseAscii(const std::string &a, const char *b) {
    const std::size_t n = std::strlen(b);
    if (a.size() != n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + 32) : ca;
        const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + 32) : cb;
        if (la != lb) return false;
    }
    return true;
}

bool IsCapturableTopLevelWindow(HWND hwnd, const std::string &title) {
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
        return false;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return false;
    }
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    // Reject click-through layered overlays (shadows, HUD sentinels, input sinks).
    if ((exStyle & WS_EX_LAYERED) != 0 && (exStyle & WS_EX_TRANSPARENT) != 0) {
        return false;
    }
    std::string trimmed = title;
    while (!trimmed.empty() && static_cast<unsigned char>(trimmed.front()) <= 0x20) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && static_cast<unsigned char>(trimmed.back()) <= 0x20) trimmed.pop_back();
    if (trimmed.empty() ||
        EqualsIgnoreCaseAscii(trimmed, "shadow") ||
        EqualsIgnoreCaseAscii(trimmed, "no_active_wnd") ||
        EqualsIgnoreCaseAscii(trimmed, "pecofence sentinel") ||
        EqualsIgnoreCaseAscii(trimmed, "program manager") ||
        EqualsIgnoreCaseAscii(trimmed, "default ime") ||
        EqualsIgnoreCaseAscii(trimmed, "msctfime ui") ||
        EqualsIgnoreCaseAscii(trimmed, "windows input experience")) {
        return false;
    }
    wchar_t className[128]{};
    const int classLen = GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));
    if (classLen > 0) {
        const std::wstring_view cls(className, static_cast<std::size_t>(classLen));
        if (cls == L"SysShadow" || cls == L"IME" || cls == L"MSCTFIME UI" ||
            cls == L"DummyDWMListenerWindow" || cls == L"EdgeUiInputTopWndClass" ||
            cls == L"Progman" || cls == L"WorkerW") {
            return false;
        }
    }
    if (!IsIconic(hwnd)) {
        RECT rc{};
        if (!GetWindowRect(hwnd, &rc)) {
            return false;
        }
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w < 48 || h < 48) {
            return false;
        }
    }
    return true;
}

// PrintWindow-only fallback capturer for windows rejected by WGC CreateForWindow.
// Never falls back to GetDC(nullptr) / screen-coordinate BitBlt so overlapping
// private windows can never leak into a single-window share (fail-closed).
class LayeredOrScreenRectWindowCapturer final : public webrtc::DesktopCapturer {
public:
    LayeredOrScreenRectWindowCapturer() = default;
    ~LayeredOrScreenRectWindowCapturer() override { ReleaseDib(); }

    bool GetSourceList(SourceList *) override { return false; }
    bool SelectSource(SourceId source) override {
        hwnd_ = reinterpret_cast<HWND>(source);
        return hwnd_ != nullptr && IsWindow(hwnd_) != FALSE;
    }
    void Start(Callback *callback) override { callback_ = callback; }
    void CaptureFrame() override {
        if (!callback_) return;
        if (!hwnd_ || !IsWindow(hwnd_)) {
            callback_->OnCaptureResult(Result::ERROR_PERMANENT, nullptr);
            return;
        }
        if (!IsWindowVisible(hwnd_) || IsIconic(hwnd_)) {
            callback_->OnCaptureResult(Result::ERROR_TEMPORARY, nullptr);
            return;
        }
        RECT rc{};
        if (FAILED(DwmGetWindowAttribute(hwnd_, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc))) ||
            rc.right <= rc.left || rc.bottom <= rc.top) {
            if (!GetWindowRect(hwnd_, &rc)) {
                callback_->OnCaptureResult(Result::ERROR_TEMPORARY, nullptr);
                return;
            }
        }
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w < 2 || h < 2 || w > 16384 || h > 16384) {
            callback_->OnCaptureResult(Result::ERROR_TEMPORARY, nullptr);
            return;
        }
        if (!EnsureDib(w, h)) {
            callback_->OnCaptureResult(Result::ERROR_PERMANENT, nullptr);
            return;
        }

        // Pre-fill sparse sample slots with an impossible premultiplied/GDI BGRA
        // sentinel (A=0x01 < B=0x04) so legitimate all-black windows (0x00000000u
        // or 0xFF000000u) overwrite the sentinel and succeed, while untouched DIBs
        // (e.g. UpdateLayeredWindow returning TRUE without drawing) fail closed.
        constexpr std::uint32_t kPrintWindowSentinel = 0x01020304u;
        const std::size_t bytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
        std::memset(dib_bits_, 0, bytes);
        auto *px = static_cast<std::uint32_t *>(dib_bits_);
        const std::size_t totalPixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        const std::size_t step = std::max<std::size_t>(1, totalPixels / 128);
        for (std::size_t i = 0; i < totalPixels; i += step) {
            px[i] = kPrintWindowSentinel;
        }

        bool captured = false;
        if (PrintWindow(hwnd_, mem_dc_, PW_RENDERFULLCONTENT) != FALSE) {
            for (std::size_t i = 0; i < totalPixels; i += step) {
                if (px[i] != kPrintWindowSentinel) {
                    captured = true;
                } else {
                    px[i] = 0u;
                }
            }
        }

        if (!captured) {
            callback_->OnCaptureResult(Result::ERROR_TEMPORARY, nullptr);
            return;
        }

        auto frame = std::make_unique<webrtc::BasicDesktopFrame>(webrtc::DesktopSize(w, h));
        const int rowBytes = w * 4;
        const auto *src = static_cast<const std::uint8_t *>(dib_bits_);
        for (int y = 0; y < h; ++y) {
            std::uint8_t *dstRow = frame->data() + y * frame->stride();
            std::memcpy(dstRow, src + static_cast<std::size_t>(y) * rowBytes, static_cast<std::size_t>(rowBytes));
            for (int x = 0; x < w; ++x) {
                dstRow[x * 4 + 3] = 0xFF;
            }
        }
        frame->set_capturer_id(webrtc::DesktopCapturerId::kWindowCapturerWinGdi);
        frame->mutable_updated_region()->SetRect(webrtc::DesktopRect::MakeWH(w, h));
        callback_->OnCaptureResult(Result::SUCCESS, std::move(frame));
    }

private:
    bool EnsureDib(int w, int h) {
        if (mem_dc_ && dib_bitmap_ && dib_bits_ && dib_w_ == w && dib_h_ == h) {
            return true;
        }
        ReleaseDib();
        mem_dc_ = CreateCompatibleDC(nullptr);
        if (!mem_dc_) return false;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down BGRA
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        dib_bitmap_ = CreateDIBSection(mem_dc_, &bmi, DIB_RGB_COLORS, &dib_bits_, nullptr, 0);
        if (!dib_bitmap_ || !dib_bits_) {
            ReleaseDib();
            return false;
        }
        old_obj_ = SelectObject(mem_dc_, dib_bitmap_);
        dib_w_ = w;
        dib_h_ = h;
        return true;
    }

    void ReleaseDib() {
        if (mem_dc_ && old_obj_) {
            SelectObject(mem_dc_, old_obj_);
            old_obj_ = nullptr;
        }
        if (dib_bitmap_) {
            DeleteObject(dib_bitmap_);
            dib_bitmap_ = nullptr;
        }
        if (mem_dc_) {
            DeleteDC(mem_dc_);
            mem_dc_ = nullptr;
        }
        dib_bits_ = nullptr;
        dib_w_ = 0;
        dib_h_ = 0;
    }

    HWND hwnd_ = nullptr;
    Callback *callback_ = nullptr;
    HDC mem_dc_ = nullptr;
    HBITMAP dib_bitmap_ = nullptr;
    HGDIOBJ old_obj_ = nullptr;
    void *dib_bits_ = nullptr;
    int dib_w_ = 0;
    int dib_h_ = 0;
};

class ComScope {
public:
    ComScope() : result_(RoInitialize(RO_INIT_MULTITHREADED)) {}
    ~ComScope() { if (SUCCEEDED(result_)) RoUninitialize(); }
private:
    HRESULT result_;
};

// Inject an error only after a real backend has delivered frames. The normal
// fallback owner still retires the backend outside its callback stack.
class FailingCaptureForProbe final : public webrtc::DesktopCapturer,
                                    private webrtc::DesktopCapturer::Callback {
public:
    FailingCaptureForProbe(std::unique_ptr<webrtc::DesktopCapturer> capture, unsigned frames)
        : capture_(std::move(capture)), limit_(frames) {}
    bool GetSourceList(SourceList* sources) override { return capture_->GetSourceList(sources); }
    bool SelectSource(SourceId source) override { return capture_->SelectSource(source); }
    void Start(webrtc::DesktopCapturer::Callback* callback) override { callback_ = callback; capture_->Start(this); }
    void SetMaxFrameRate(uint32_t rate) override { capture_->SetMaxFrameRate(rate); }
    void CaptureFrame() override {
        if (delivered_ >= limit_) callback_->OnCaptureResult(Result::ERROR_PERMANENT, nullptr);
        else capture_->CaptureFrame();
    }
private:
    void OnCaptureResult(Result result, std::unique_ptr<webrtc::DesktopFrame> frame) override {
        if (result == Result::SUCCESS && frame) ++delivered_;
        callback_->OnCaptureResult(result, std::move(frame));
    }
    std::unique_ptr<webrtc::DesktopCapturer> capture_;
    webrtc::DesktopCapturer::Callback* callback_ = nullptr;
    unsigned limit_, delivered_ = 0;
};

std::unique_ptr<webrtc::DesktopCapturer> InjectCaptureFailure(
        std::unique_ptr<webrtc::DesktopCapturer> capture, unsigned frames) {
    if (capture && frames) return std::make_unique<FailingCaptureForProbe>(std::move(capture), frames);
    return capture;
}

class DesktopCapture final : public IDesktopCapture, private webrtc::DesktopCapturer::Callback {
public:
    explicit DesktopCapture(DesktopCaptureProbeOptions probe) : probe_(std::move(probe)) {}
    ~DesktopCapture() override { Stop(); }
    bool HasExternalCaptureBorder() const override {
        return external_border_active_.load(std::memory_order_acquire);
    }
    bool SetQuality(ScreenShareQuality quality, uint64_t revision, QualityCallback applied) override {
        if (!quality.valid()) return false;
        {
            std::lock_guard lock(wait_mutex_);
            if (revision < requested_revision_) return false;
            if (source_width_ > 0 && !ResolveScreenShareProfile(source_width_, source_height_, quality, revision)) return false;
            requested_quality_ = quality;
            requested_revision_ = revision;
            requested_callback_ = std::move(applied);
            ++mailbox_sequence_;
        }
        wake_.notify_all();
        return true;
    }
    void Start(DesktopSource source, FrameCallback frame, EndCallback ended) override {
        Stop();
        {
            std::lock_guard lock(wait_mutex_);
            source_width_ = source_height_ = 0;
        }
        frame_ = std::move(frame);
        ended_ = std::move(ended);
        backend_seen_ = false;
        backend_id_ = 0;
        external_border_active_.store(false, std::memory_order_release);
        stopped_ = false;
        last_frame_ns_.store(NowNs(), std::memory_order_relaxed);
        converter_ = std::thread([this] { ConvertLoop(); });
        worker_ = std::thread([this, source = std::move(source)] {
            ComScope com;
            try {
                const bool window = source.kind == DesktopSourceKind::Window;
                const bool wgc_supported = !probe_.simulate_wgc_unsupported &&
                    (!window || probe_.allow_wgc_window) &&
                    (window && probe_.use_legacy_wgc_window
                        ? webrtc::IsWgcSupported(webrtc::CaptureType::kWindow)
                        : IsOwnedWgcSupported(source.kind));
                std::unique_ptr<webrtc::DesktopCapturer> capturer;
                if (window && probe_.use_legacy_wgc_window) {
                    capturer = MakeCapturer(source.kind, wgc_supported);
                } else if (window) {
                    capturer = std::make_unique<ScreenCaptureFallback>(
                        std::vector<ScreenCaptureFallback::Backend>{
                            {[this, wgc_supported]() -> std::unique_ptr<webrtc::DesktopCapturer> {
                                return wgc_supported
                                    ? CreateOwnedWgcWindowGpuCapturer(
                                        [this](auto phase) { Notify(phase); })
                                    : nullptr;
                            }, true},
                            {[] { return MakeCapturer(DesktopSourceKind::Window, false); }, true},
                            {[]() -> std::unique_ptr<webrtc::DesktopCapturer> {
                                return std::make_unique<LayeredOrScreenRectWindowCapturer>();
                            }, true},
                        });
                } else {
                    capturer = std::make_unique<ScreenCaptureFallback>(
                        std::vector<ScreenCaptureFallback::Backend>{
                            {[this]() -> std::unique_ptr<webrtc::DesktopCapturer> {
                                if (probe_.simulate_dxgi_unsupported ||
                                    !webrtc::ScreenCapturerWinDirectx::IsSupported()) return nullptr;
                                return InjectCaptureFailure(
                                    CreateOwnedDxgiScreenGpuCapturer(),
                                    probe_.simulate_dxgi_failure_after_frames);
                            }},
                            {[this]() -> std::unique_ptr<webrtc::DesktopCapturer> {
                                if (probe_.simulate_dxgi_unsupported ||
                                    !webrtc::ScreenCapturerWinDirectx::IsSupported()) return nullptr;
                                return InjectCaptureFailure(
                                    std::make_unique<webrtc::ScreenCapturerWinDirectx>(Options()),
                                    probe_.simulate_dxgi_failure_after_frames);
                            }},
                            {[this, wgc_supported]() -> std::unique_ptr<webrtc::DesktopCapturer> {
                                return wgc_supported
                                    ? InjectCaptureFailure(CreateOwnedWgcScreenGpuCapturer(
                                        [this](auto phase) { Notify(phase); }),
                                        probe_.simulate_wgc_failure_after_frames) : nullptr;
                            }, true},
                            {[] { return MakeCapturer(DesktopSourceKind::Screen); }, true}
                        });
                }
                if (capturer) Notify(DesktopCaptureProbePhase::Created);
                if (!capturer || !capturer->SelectSource(source.id)) {
                    capturer.reset();
                    Notify(DesktopCaptureProbePhase::Destroyed);
                    Fail(CaptureFailure::SourceUnavailable);
                    return;
                }
                capturer->Start(this);
                Notify(DesktopCaptureProbePhase::Started);
                ScreenCaptureDeadline deadline;
                uint64_t applied_sequence = ~uint64_t{0};
                while (!stopped_.load(std::memory_order_acquire)) {
                    bool changed = false;
                    {
                        std::lock_guard lock(wait_mutex_);
                        if (applied_sequence != mailbox_sequence_) {
                            applied_sequence = mailbox_sequence_;
                            active_quality_ = requested_quality_;
                            active_revision_ = requested_revision_;
                            active_callback_ = requested_callback_;
                            changed = true;
                        }
                    }
                    if (changed) {
                        capturer->SetMaxFrameRate(active_quality_.fps);
                        deadline.Reset(std::chrono::steady_clock::now(), active_quality_.fps);
                    }
                    // WGC may keep returning its cached last frame after the
                    // target closes; successful CaptureFrame alone is not an
                    // ended signal. Observe the selected window's lifetime.
                    if (source.kind == DesktopSourceKind::Window &&
                        !IsWindow(reinterpret_cast<HWND>(source.id))) {
                        Fail(CaptureFailure::WindowClosed);
                        break;
                    }
                    // Plan the next slot before capture/conversion. Computing
                    // it after an overrun adds an entire idle period to work
                    // that has already exceeded the requested interval.
                    const auto capture_started = std::chrono::steady_clock::now();
                    const auto next_capture = deadline.Advance(capture_started);
                    backend_time_us_ = 0;
                    capturer->CaptureFrame();
                    if (window && std::chrono::nanoseconds(NowNs() - last_frame_ns_.load(std::memory_order_relaxed)) > 5s)
                        Fail(CaptureFailure::FrameTimeout);
                    const auto capture_finished = probe_.on_capture_timing ? std::chrono::steady_clock::now()
                                                                          : capture_started;
                    {
                        std::unique_lock lock(wait_mutex_);
                        wake_.wait_until(lock, next_capture,
                            [this, applied_sequence] { return stopped_.load() || mailbox_sequence_ != applied_sequence; });
                    }
                    if (probe_.on_capture_timing) probe_.on_capture_timing(
                        std::chrono::duration_cast<std::chrono::microseconds>(capture_finished-capture_started).count(),
                        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-capture_finished).count(),
                        backend_time_us_);
                }
                capturer.reset();
                Notify(DesktopCaptureProbePhase::Destroyed);
            } catch (...) {
                Fail(CaptureFailure::WorkerException);
            }
        });
    }
    void Stop() override {
        stopped_.store(true, std::memory_order_release);
        wake_.notify_all();
        conversion_wake_.notify_all();
        const bool joined = worker_.joinable() || converter_.joinable();
        if (worker_.joinable()) worker_.join();
        if (converter_.joinable()) converter_.join();
        {
            std::lock_guard lock(conversion_mutex_);
            pending_.reset();
        }
        if (joined) Notify(DesktopCaptureProbePhase::Joined);
        frame_ = {};
        ended_ = {};
        scaled_texture_ = nullptr;
        scaled_source_ = nullptr;
        gpu_converter_.reset();
        converted_.reset();
        scaled_.reset();
        last_applied_.reset();
        std::vector<std::uint8_t>{}.swap(prev_gdi_bgra_);
        prev_gdi_w_ = 0;
        prev_gdi_h_ = 0;
        static_policy_.Reset();
    }
private:
    struct PendingFrame {
        std::unique_ptr<webrtc::DesktopFrame> frame;
        ScreenShareFrameProfile profile;
        QualityCallback applied;
        bool has_damage = true;
    };
    static std::int64_t NowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void ConvertLoop() noexcept {
        try {
            while (!stopped_.load(std::memory_order_acquire)) {
                std::optional<PendingFrame> pending;
                {
                    std::unique_lock lock(conversion_mutex_);
                    conversion_wake_.wait(lock, [this] { return stopped_.load() || pending_.has_value(); });
                    if (stopped_.load()) break;
                    pending = std::move(pending_);
                    pending_.reset();
                }
                const auto started = probe_.on_conversion_timing ? NowNs() : 0;
                ConvertAndDeliver(*pending);
                if (probe_.on_conversion_timing) probe_.on_conversion_timing((NowNs()-started)/1000);
            }
        } catch (...) { Fail(CaptureFailure::ConversionException); }
        gpu_converter_.reset();
    }
    void Notify(DesktopCaptureProbePhase phase, std::uint32_t capturer_id = 0) noexcept {
        if (!probe_.on_event) return;
        try { probe_.on_event({phase, capturer_id, GetCurrentThreadId()}); }
        catch (...) {}
    }
    void Fail(CaptureFailure failure) {
        if (!stopped_.exchange(true)) {
            observed_failure.store(failure, std::memory_order_relaxed);
            observed_failures.fetch_add(1, std::memory_order_release);
            if (ended_) ended_();
        }
        wake_.notify_all();
        conversion_wake_.notify_all();
    }
    void OnCaptureResult(webrtc::DesktopCapturer::Result result,
                         std::unique_ptr<webrtc::DesktopFrame> frame) override {
        if (stopped_.load(std::memory_order_acquire)) return;
        if (result == webrtc::DesktopCapturer::Result::ERROR_PERMANENT) {
            Fail(CaptureFailure::BackendPermanent);
            return;
        }
        if (result != webrtc::DesktopCapturer::Result::SUCCESS || !frame) return;
        if (probe_.on_capture_timing) backend_time_us_ = std::max<int64_t>(0,frame->capture_time_ms()) * 1000;
        const std::uint32_t raw_capturer_id = frame->capturer_id() & ~kD3d11TextureDesktopFrameCapturerIdBit;
        observed_backend.store(raw_capturer_id, std::memory_order_relaxed);
        observed_frames.fetch_add(1, std::memory_order_relaxed);
        if (!backend_seen_ || raw_capturer_id != backend_id_) {
            external_border_active_.store(raw_capturer_id == webrtc::DesktopCapturerId::kWgcCapturerWin,
                std::memory_order_release);
            backend_seen_ = true;
            backend_id_ = raw_capturer_id;
            Notify(DesktopCaptureProbePhase::BackendFrame, backend_id_);
        }
        const int w = frame->size().width(), h = frame->size().height();
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384 || frame->stride() < w * 4) {
            Fail(CaptureFailure::InvalidFrame);
            return;
        }
        {
            std::lock_guard lock(wait_mutex_);
            source_width_ = w; source_height_ = h;
        }
        const auto profile = ResolveScreenShareProfile(w, h, active_quality_, active_revision_);
        if (!profile) {
            if (w >= 2 && h >= 2) Fail(CaptureFailure::UnsupportedQuality);
            return;
        }
        // Keep the window capture watchdog alive on valid backend frames even when
        // static-frame suppression skips downstream conversion/delivery.
        last_frame_ns_.store(NowNs(), std::memory_order_relaxed);
        const bool incoming_is_gpu = D3d11TextureDesktopFrame::FromDesktopFrame(frame.get()) != nullptr;
        const bool incoming_is_gdi =
            raw_capturer_id == webrtc::DesktopCapturerId::kWindowCapturerWinGdi ||
            raw_capturer_id == webrtc::DesktopCapturerId::kScreenCapturerWinGdi;
        bool incoming_has_damage =
            (incoming_is_gpu || !incoming_is_gdi) ? !frame->updated_region().is_empty() : true;
        {
            std::lock_guard lock(conversion_mutex_);
            if (stopped_.load()) return;
            // Preserve damage if a static poll overwrites an unconsumed damaged frame
            // while ConvertAndDeliver is still processing the previous frame.
            if (pending_.has_value() && pending_->has_damage) {
                incoming_has_damage = true;
            }
            // One in-flight frame plus one newest pending frame. The backend
            // retains its device owner and never waits for conversion/delivery.
            pending_ = PendingFrame{std::move(frame), *profile, active_callback_, incoming_has_damage};
        }
        conversion_wake_.notify_one();
    }
    void ConvertAndDeliver(const PendingFrame& pending) {
        const auto& frame = pending.frame;
        const auto& profile = pending.profile;
        const int w = frame->size().width(), h = frame->size().height();
        const std::int64_t now_ns = NowNs();
        last_frame_ns_.store(now_ns, std::memory_order_relaxed);

        const auto* gpu_frame = D3d11TextureDesktopFrame::FromDesktopFrame(frame.get());
        const std::uint32_t raw_capturer_id =
            frame->capturer_id() & ~kD3d11TextureDesktopFrameCapturerIdBit;
        const bool is_gdi_backend =
            raw_capturer_id == webrtc::DesktopCapturerId::kWindowCapturerWinGdi ||
            raw_capturer_id == webrtc::DesktopCapturerId::kScreenCapturerWinGdi;
        const bool profile_changed = !last_applied_ || *last_applied_ != profile;

        bool has_damage = true;
        if (gpu_frame || !is_gdi_backend) {
            // Zero-copy damage signal from WGC / DXGI updated_region (preserved across mailbox overwrite).
            has_damage = pending.has_damage;
            if (!prev_gdi_bgra_.empty()) {
                std::vector<std::uint8_t>{}.swap(prev_gdi_bgra_);
                prev_gdi_w_ = 0;
                prev_gdi_h_ = 0;
            }
        } else {
            has_damage = cohavora::core::screen_share::CompareAndUpdateBgraFrame(
                frame->data(), frame->stride(), w, h,
                prev_gdi_bgra_, prev_gdi_w_, prev_gdi_h_);
        }

        const auto decision = static_policy_.Evaluate(now_ns / 1000, has_damage, profile_changed);
        if (!decision.should_emit) {
            return;
        }

        if (gpu_frame) {
            const auto& prepared = gpu_frame->preparedNV12();
            if (scaled_source_ != prepared || (scaled_texture_ &&
                (scaled_texture_->width() != profile.width || scaled_texture_->height() != profile.height))) {
                scaled_texture_ = nullptr;
                scaled_source_ = nullptr;
            }
            webrtc::scoped_refptr<webrtc::VideoFrameBuffer> nv12;
            if (prepared && !probe_.force_cpu_conversion) {
                if (prepared->width() == profile.width && prepared->height() == profile.height) {
                    nv12 = prepared;
                } else {
                    // WGC/DXGI can repeat a static image. Scale each snapshot once per
                    // target size and keep the full-resolution source for quality changes.
                    if (!scaled_texture_) {
                        scaled_texture_ = prepared->Scale(profile.width, profile.height);
                        if (scaled_texture_) scaled_source_ = prepared;
                    }
                    nv12 = scaled_texture_;
                }
            } else if (!probe_.force_cpu_conversion) {
                if (!gpu_converter_ || gpu_converter_->device() != gpu_frame->device()) {
                    gpu_converter_ = std::make_unique<D3d11VideoProcessorConverter>(
                        gpu_frame->device(), gpu_frame->adapter_luid(), gpu_frame->device_context_mutex());
                }
                const int src_w = gpu_frame->texture_width() > 0 ? gpu_frame->texture_width() : w;
                const int src_h = gpu_frame->texture_height() > 0 ? gpu_frame->texture_height() : h;
                nv12 = gpu_converter_->ConvertAndScale(
                    gpu_frame->texture(), src_w, src_h, profile.width, profile.height,
                    0, 0, /*direct_input_only=*/false, gpu_frame->rotation());
            }
            if (nv12) {
                const bool nv12_native = nv12->type() == webrtc::VideoFrameBuffer::Type::kNative;
                VideoFrame delivered_gpu(std::move(nv12), VideoBufferType::NV12);
                delivered_gpu.setIsRepeatFrame(decision.is_repeat_frame);
                last_frame_ns_.store(NowNs(), std::memory_order_relaxed);
                if (!stopped_.load(std::memory_order_acquire) && frame_) {
                    auto &count = nv12_native ? delivered_native : delivered_cpu;
                    count.fetch_add(1, std::memory_order_relaxed);
                    frame_(delivered_gpu);
                    if (!stopped_.load(std::memory_order_acquire) &&
                        (!last_applied_ || *last_applied_ != profile)) {
                        last_applied_ = profile;
                        if (pending.applied) pending.applied(profile);
                    }
                }
                return;
            }
            // If GPU VideoProcessor conversion fails on this adapter, ensure CPU BGRA
            // bytes are mapped before falling back to the Phase 1 libyuv path.
            if (probe_.force_cpu_conversion) forced_cpu_fallbacks.fetch_add(1, std::memory_order_relaxed);
            if (!gpu_frame->EnsureCpuData() || !gpu_frame->cpu_populated()) {
                Fail(CaptureFailure::Conversion);
                return;
            }
        } else {
            gpu_converter_.reset();
        }
        scaled_texture_ = nullptr;
        scaled_source_ = nullptr;

        // Reuse the converter's already-converted CPU NV12 buffer on static keepalive
        // ticks without holding a second cross-frame reference that would break
        // overwriteNV12()'s exclusive-buffer reuse on the next damaged frame.
        if (decision.is_repeat_frame && !profile_changed && !probe_.force_cpu_conversion) {
            const VideoFrame* cached_cpu = nullptr;
            if (profile.width == w && profile.height == h) {
                if (converted_ && converted_->width() == w && converted_->height() == h &&
                    converted_->type() == VideoBufferType::NV12) {
                    cached_cpu = &*converted_;
                }
            } else if (scaled_ && scaled_->width() == profile.width && scaled_->height() == profile.height &&
                       scaled_->type() == VideoBufferType::NV12) {
                cached_cpu = &*scaled_;
            }
            if (cached_cpu) {
                VideoFrame repeat_cpu = *cached_cpu;
                repeat_cpu.setIsRepeatFrame(true);
                last_frame_ns_.store(NowNs(), std::memory_order_relaxed);
                if (!stopped_.load(std::memory_order_acquire) && frame_) {
                    delivered_cpu.fetch_add(1, std::memory_order_relaxed);
                    frame_(repeat_cpu);
                }
                return;
            }
        }

        if (!converted_ || converted_->width() != w || converted_->height() != h ||
                converted_->type() != VideoBufferType::NV12) {
            converted_ = VideoFrame::createUninit(w, h, VideoBufferType::NV12);
        }
        auto& output = *converted_;
        const int uv_stride = ((w + 1) / 2) * 2;
        auto* y = output.overwriteNV12();
        auto* uv = y + static_cast<std::size_t>(w) * h;
        // DesktopFrame BGRA bytes are libyuv's little-endian ARGB input.
        if (libyuv::ARGBToNV12(frame->data(), frame->stride(), y, w, uv, uv_stride, w, h) != 0) {
            Fail(CaptureFailure::Conversion);
            return;
        }
        const VideoFrame* delivered = &output;
        if (profile.width != w || profile.height != h) {
            const int dw = profile.width, dh = profile.height;
            if (!scaled_ || scaled_->width() != dw || scaled_->height() != dh ||
                    scaled_->type() != VideoBufferType::NV12) {
                scaled_ = VideoFrame::createUninit(dw, dh, VideoBufferType::NV12);
            }
            const int duv_stride = ((dw + 1) / 2) * 2;
            auto* dy = scaled_->overwriteNV12();
            auto* duv = dy + static_cast<std::size_t>(dw) * dh;
            if (libyuv::NV12Scale(y, w, uv, uv_stride, w, h,
                    dy, dw, duv, duv_stride, dw, dh, libyuv::kFilterBox) != 0) {
                Fail(CaptureFailure::Scaling);
                return;
            }
            delivered = &*scaled_;
        } else scaled_.reset();
        VideoFrame delivered_cpu_frame = *delivered;
        delivered_cpu_frame.setIsRepeatFrame(decision.is_repeat_frame);
        last_frame_ns_.store(NowNs(), std::memory_order_relaxed);
        if (!stopped_.load(std::memory_order_acquire) && frame_) {
            delivered_cpu.fetch_add(1, std::memory_order_relaxed);
            frame_(delivered_cpu_frame);
            if (!stopped_.load(std::memory_order_acquire) && (!last_applied_ || *last_applied_ != profile)) {
                last_applied_ = profile;
                if (pending.applied) pending.applied(profile);
            }
        }
    }
    std::atomic<bool> stopped_{true};
    std::atomic<bool> external_border_active_{false};
    std::thread worker_, converter_;
    std::mutex conversion_mutex_;
    std::condition_variable conversion_wake_;
    std::optional<PendingFrame> pending_; // conversion_mutex_, at most one
    std::mutex wait_mutex_;
    std::condition_variable wake_;
    ScreenShareQuality requested_quality_, active_quality_;
    uint64_t requested_revision_ = 0, active_revision_ = 0, mailbox_sequence_ = 0;
    int source_width_ = 0, source_height_ = 0; // wait_mutex_
    QualityCallback requested_callback_, active_callback_;
    std::optional<ScreenShareFrameProfile> last_applied_; // converter only
    std::unique_ptr<D3d11VideoProcessorConverter> gpu_converter_; // converter only
    webrtc::scoped_refptr<D3d11Nv12FrameBuffer> scaled_source_;
    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> scaled_texture_;
    std::optional<VideoFrame> converted_, scaled_; // converter-owned reusable buffers
    cohavora::core::screen_share::ScreenShareStaticFramePolicy static_policy_; // converter only
    std::vector<std::uint8_t> prev_gdi_bgra_; // converter only, released via swap on Stop()
    int prev_gdi_w_ = 0;
    int prev_gdi_h_ = 0;
    FrameCallback frame_;
    EndCallback ended_;
    std::atomic<std::int64_t> last_frame_ns_{0};
    DesktopCaptureProbeOptions probe_;
    std::uint32_t backend_id_ = 0;
    bool backend_seen_ = false;
    std::uint64_t backend_time_us_ = 0;
};
} // namespace

DesktopCaptureObservation ObserveDesktopCapture() {
    using namespace webrtc::DesktopCapturerId;
    const auto id = observed_backend.load(std::memory_order_relaxed);
    const char* backend = "unknown";
    if (id == kWgcCapturerWin) backend = "wgc";
    else if (id == kScreenCapturerWinDirectx) backend = "dxgi";
    else if (id == kWindowCapturerWinGdi || id == kScreenCapturerWinGdi) backend = "gdi";
    const auto failures = observed_failures.load(std::memory_order_acquire);
    const auto binding_failures = observed_binding_failures.load(std::memory_order_acquire);
    return {backend, observed_frames.load(std::memory_order_relaxed),
        failures, FailureName(observed_failure.load(std::memory_order_relaxed)),
        binding_failures, FailureName(observed_binding_failure.load(std::memory_order_relaxed)),
        delivered_native.load(std::memory_order_relaxed), delivered_cpu.load(std::memory_order_relaxed),
        forced_cpu_fallbacks.load(std::memory_order_relaxed)};
}

std::vector<DesktopSource> EnumerateDesktopSources() {
    ComScope com;
    std::vector<DesktopSource> result;
    for (auto kind : {DesktopSourceKind::Screen, DesktopSourceKind::Window}) {
        auto capturer = MakeCapturer(kind);
        webrtc::DesktopCapturer::SourceList sources;
        if (!capturer || !capturer->GetSourceList(&sources)) continue;
        for (const auto& source : sources) {
            if (kind == DesktopSourceKind::Window &&
                !IsCapturableTopLevelWindow(reinterpret_cast<HWND>(source.id), source.title)) {
                continue;
            }
            result.push_back({kind, source.id, source.title});
        }
    }
    return result;
}

std::unique_ptr<IDesktopCapture> CreateDesktopCapture() {
    return CreateDesktopCaptureForProbe(DesktopCaptureProbeOptions{});
}

std::unique_ptr<IDesktopCapture> CreateDesktopCaptureForProbe(DesktopCaptureProbeOptions probe) {
    return std::make_unique<DesktopCapture>(std::move(probe));
}

std::optional<ScreenBinding> ResolveScreenBinding(
        const DesktopSource &source, std::uint64_t sourceEpoch,
        std::string shareSessionId) {
    if (source.kind != DesktopSourceKind::Screen || sourceEpoch == 0 ||
        shareSessionId.empty()) return std::nullopt;
    webrtc::DesktopCapturer::SourceList screens;
    std::vector<std::string> deviceNames;
    if (!webrtc::GetScreenList(&screens, &deviceNames) ||
        screens.size() != deviceNames.size()) return std::nullopt;
    std::optional<std::size_t> matched;
    for (std::size_t index = 0; index < screens.size(); ++index) {
        if (screens[index].id != source.id) continue;
        if (matched) return std::nullopt;
        matched = index;
    }
    if (!matched) return std::nullopt;

    const auto selectedName = DecodeSelectedDisplayName(deviceNames[*matched]);
    if (!selectedName) return std::nullopt;
    const auto observation = ObserveDisplayIdentity(source.id);
    if (!observation) return std::nullopt;
    if (!screen_display_identity::MatchesSelectedDisplay(*observation, *selectedName)) return std::nullopt;
    const auto& identity = observation->identity;
    const auto& geometry = observation->geometry;
    const int width = geometry.width;
    const int height = geometry.height;
    if (width < 320 || height < 180 || width > 16384 || height > 16384) return std::nullopt;
    const double scale = std::min(1.0, 4096.0 / std::max(width, height));

    ScreenBinding result;
    result.share_session_id = std::move(shareSessionId);
    result.source_epoch = sourceEpoch;
    result.source_id = source.id;
    result.display_name = deviceNames[*matched];
    result.device_key = identity.root_key;
    result.display_identity_bound = true;
    result.display_session_id = identity.session;
    result.root_display_name = identity.name;
    result.remote_child_identity = identity.remote_child;
    result.child_display_name = identity.child.name;
    result.child_device_key = identity.child.key;
    result.child_device_id = identity.child.id;
    result.physical_x = geometry.x;
    result.physical_y = geometry.y;
    result.physical_width = width;
    result.physical_height = height;
    result.canonical_width = std::max(320, static_cast<int>(std::lround(width * scale)));
    result.canonical_height = std::max(180, static_cast<int>(std::lround(height * scale)));
    return result;
}

ScreenBindingStatus CheckScreenBinding(const ScreenBinding &binding) {
    if (binding.display_identity_bound) {
        if (binding.source_epoch == 0 || binding.share_session_id.empty() ||
            binding.root_display_name.empty() ||
            (binding.remote_child_identity ? (!binding.device_key.empty() || binding.child_display_name.empty() ||
                binding.child_device_key.empty() || binding.child_device_id.empty()) : binding.device_key.empty()))
            return RejectBinding(BindingFailure::InvalidBinding);
        screen_display_identity::Identity expected{binding.source_id, binding.display_session_id,
            binding.root_display_name, binding.device_key, binding.remote_child_identity,
            {binding.remote_child_identity, binding.child_display_name, binding.child_device_key, binding.child_device_id}};
        const auto observation = ObserveDisplayIdentity(binding.source_id);
        if (!observation) return RejectBinding(BindingFailure::ScreenUnavailable);
        if (observation->identity != expected) return RejectBinding(BindingFailure::DeviceChanged);
        const screen_display_identity::Geometry original{binding.physical_x, binding.physical_y,
            binding.physical_width, binding.physical_height};
        if (observation->geometry != original) return RejectBinding(BindingFailure::GeometryChanged);
        return ScreenBindingStatus::Valid;
    }

    if (binding.source_epoch == 0 || binding.share_session_id.empty() ||
        binding.device_key.empty()) return RejectBinding(BindingFailure::InvalidBinding);
    HMONITOR monitor = nullptr;
    std::wstring currentKey;
    if (!webrtc::GetHmonitorFromDeviceIndex(binding.source_id, &monitor) || !monitor)
        return RejectBinding(BindingFailure::MonitorUnavailable);
    if (!webrtc::IsMonitorValid(monitor)) return RejectBinding(BindingFailure::MonitorInvalid);
    if (!webrtc::IsScreenValid(binding.source_id, &currentKey)) return RejectBinding(BindingFailure::ScreenUnavailable);
    if (currentKey != binding.device_key) return RejectBinding(BindingFailure::DeviceChanged);
    const auto rect = webrtc::GetScreenRect(binding.source_id, binding.device_key);
    if (rect.is_empty()) return RejectBinding(BindingFailure::EmptyGeometry);
    if (rect.left() != binding.physical_x || rect.top() != binding.physical_y ||
        rect.width() != binding.physical_width || rect.height() != binding.physical_height)
        return RejectBinding(BindingFailure::GeometryChanged);
    return ScreenBindingStatus::Valid;
}
bool ValidateScreenBinding(const ScreenBinding &binding) {
    return CheckScreenBinding(binding) == ScreenBindingStatus::Valid;
}
bool DesktopCaptureSupported() { return true; }
} // namespace livekit
