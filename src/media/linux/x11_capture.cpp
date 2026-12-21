// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "x11_capture.h"
#include "../screen_share_quality.h"
#include "../../core/screen_share/screen_share_static_frame_policy.h"

#include <libyuv.h>

#include <dlfcn.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/composite.h>
#include <X11/extensions/randr.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace livekit::linux_capture {
namespace {

using Clock = std::chrono::steady_clock;

// Standard LP64 Xlib RandR ABI structs so we can dlopen libXrandr.so.2 without
// requiring libxrandr-dev headers on the build host.
using RROutput = XID;
using RRCrtc = XID;
using RRMode = XID;
using Picture = XID;

struct CohavoraXRRMonitorInfo {
    Atom name;
    Bool primary;
    Bool automatic;
    int noutput;
    int x;
    int y;
    int width;
    int height;
    int mwidth;
    int mheight;
    RROutput* outputs;
};

struct CohavoraXRRScreenResources {
    Time timestamp;
    Time configTimestamp;
    int ncrtc;
    RRCrtc* crtcs;
    int noutput;
    RROutput* outputs;
    int nmode;
    void* modes;
};

struct CohavoraXRROutputInfo {
    Time timestamp;
    RRCrtc crtc;
    char* name;
    int nameLen;
    unsigned long mm_width;
    unsigned long mm_height;
    Connection connection;
    SubpixelOrder subpixel_order;
    int ncrtc;
    RRCrtc* crtcs;
    int nclone;
    RROutput* clones;
    int nmode;
    int npreferred;
    RRMode* modes;
};

struct CohavoraXRRCrtcInfo {
    Time timestamp;
    int x;
    int y;
    unsigned int width;
    unsigned int height;
    RRMode mode;
    Rotation rotation;
    int noutput;
    RROutput* outputs;
    Rotation rotations;
    int npossible;
    RROutput* possible;
};

constexpr Connection kRRConnected = 0;
#if defined(RRScreenChangeNotifyMask)
constexpr int kRRScreenChangeNotifyMask = RRScreenChangeNotifyMask;
#else
constexpr int kRRScreenChangeNotifyMask = (1 << 0);
#endif
#if defined(RRCrtcChangeNotifyMask)
constexpr int kRRCrtcChangeNotifyMask = RRCrtcChangeNotifyMask;
#else
constexpr int kRRCrtcChangeNotifyMask = (1 << 1);
#endif
#if defined(RROutputChangeNotifyMask)
constexpr int kRROutputChangeNotifyMask = RROutputChangeNotifyMask;
#else
constexpr int kRROutputChangeNotifyMask = (1 << 2);
#endif
#if defined(RRScreenChangeNotify)
constexpr int kRRScreenChangeNotify = RRScreenChangeNotify;
#else
constexpr int kRRScreenChangeNotify = 0;
#endif
#if defined(RRNotify)
constexpr int kRRNotify = RRNotify;
#else
constexpr int kRRNotify = 1;
#endif

std::atomic<std::uint64_t> g_x11_frames{0};
std::atomic<std::uint64_t> g_x11_failures{0};
std::atomic<const char*> g_x11_failure_reason{"none"};
std::atomic<std::uint64_t> g_x11_binding_failures{0};
std::atomic<const char*> g_x11_binding_failure_reason{"none"};
std::atomic<const char*> g_x11_backend{"unknown"};

bool HasEnvVar(const char* name) {
    const char* v = std::getenv(name);
    return v && *v;
}

std::wstring Utf8ToWideBasic(const std::string& input) {
    std::wstring out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<wchar_t>(ch));
    }
    return out;
}

class X11ExtApi final {
public:
    // libXext (MIT-SHM)
    decltype(&::XShmQueryExtension) shm_query_extension = nullptr;
    decltype(&::XShmQueryVersion) shm_query_version = nullptr;
    decltype(&::XShmCreateImage) shm_create_image = nullptr;
    decltype(&::XShmAttach) shm_attach = nullptr;
    decltype(&::XShmDetach) shm_detach = nullptr;
    decltype(&::XShmGetImage) shm_get_image = nullptr;
    bool has_shm = false;

    // libXrandr
    using FnRRQueryExtension = Bool (*)(Display*, int*, int*);
    using FnRRQueryVersion = Status (*)(Display*, int*, int*);
    using FnRRSelectInput = void (*)(Display*, Window, int);
    using FnRRUpdateConfiguration = int (*)(XEvent*);
    using FnRRGetMonitors = CohavoraXRRMonitorInfo* (*)(Display*, Window, Bool, int*);
    using FnRRFreeMonitors = void (*)(CohavoraXRRMonitorInfo*);
    using FnRRGetScreenResources = CohavoraXRRScreenResources* (*)(Display*, Window);
    using FnRRFreeScreenResources = void (*)(CohavoraXRRScreenResources*);
    using FnRRGetOutputInfo = CohavoraXRROutputInfo* (*)(Display*, CohavoraXRRScreenResources*, RROutput);
    using FnRRFreeOutputInfo = void (*)(CohavoraXRROutputInfo*);
    using FnRRGetCrtcInfo = CohavoraXRRCrtcInfo* (*)(Display*, CohavoraXRRScreenResources*, RRCrtc);
    using FnRRFreeCrtcInfo = void (*)(CohavoraXRRCrtcInfo*);

    FnRRQueryExtension rr_query_extension = nullptr;
    FnRRQueryVersion rr_query_version = nullptr;
    FnRRSelectInput rr_select_input = nullptr;
    FnRRUpdateConfiguration rr_update_configuration = nullptr;
    FnRRGetMonitors rr_get_monitors = nullptr;
    FnRRFreeMonitors rr_free_monitors = nullptr;
    FnRRGetScreenResources rr_get_screen_resources_current = nullptr;
    FnRRGetScreenResources rr_get_screen_resources = nullptr;
    FnRRFreeScreenResources rr_free_screen_resources = nullptr;
    FnRRGetOutputInfo rr_get_output_info = nullptr;
    FnRRFreeOutputInfo rr_free_output_info = nullptr;
    FnRRGetCrtcInfo rr_get_crtc_info = nullptr;
    FnRRFreeCrtcInfo rr_free_crtc_info = nullptr;
    bool has_randr = false;
    bool has_randr_monitors = false;

    // libXcomposite
    using FnCompositeQueryExtension = Bool (*)(Display*, int*, int*);
    using FnCompositeQueryVersion = Status (*)(Display*, int*, int*);
    using FnCompositeRedirectWindow = void (*)(Display*, Window, int);
    using FnCompositeUnredirectWindow = void (*)(Display*, Window, int);
    using FnCompositeNameWindowPixmap = Pixmap (*)(Display*, Window);

    FnCompositeQueryExtension composite_query_extension = nullptr;
    FnCompositeQueryVersion composite_query_version = nullptr;
    FnCompositeRedirectWindow composite_redirect_window = nullptr;
    FnCompositeUnredirectWindow composite_unredirect_window = nullptr;
    FnCompositeNameWindowPixmap composite_name_window_pixmap = nullptr;
    bool has_composite = false;

    // libXfixes
    decltype(&::XFixesQueryExtension) fixes_query_extension = nullptr;
    decltype(&::XFixesGetCursorImage) fixes_get_cursor_image = nullptr;
    bool has_fixes = false;

    static const X11ExtApi& Get() {
        static const X11ExtApi api;
        return api;
    }

private:
    template <typename Fn>
    bool Resolve(void* handle, Fn& out, const char* sym) {
        out = handle ? reinterpret_cast<Fn>(::dlsym(handle, sym)) : nullptr;
        return out != nullptr;
    }

    static void* OpenDso(const char* primary, const char* fallback = nullptr) {
        void* h = ::dlopen(primary, RTLD_NOW | RTLD_LOCAL);
        if (!h && fallback) {
            h = ::dlopen(fallback, RTLD_NOW | RTLD_LOCAL);
        }
        return h;
    }

    X11ExtApi() {
        xext_ = OpenDso("libXext.so.6", "libXext.so");
        if (xext_) {
            has_shm =
                Resolve(xext_, shm_query_extension, "XShmQueryExtension") &&
                Resolve(xext_, shm_query_version, "XShmQueryVersion") &&
                Resolve(xext_, shm_create_image, "XShmCreateImage") &&
                Resolve(xext_, shm_attach, "XShmAttach") &&
                Resolve(xext_, shm_detach, "XShmDetach") &&
                Resolve(xext_, shm_get_image, "XShmGetImage");
        }

        xrandr_ = OpenDso("libXrandr.so.2", "libXrandr.so");
        if (xrandr_) {
            has_randr =
                Resolve(xrandr_, rr_query_version, "XRRQueryVersion") &&
                Resolve(xrandr_, rr_get_screen_resources, "XRRGetScreenResources") &&
                Resolve(xrandr_, rr_free_screen_resources, "XRRFreeScreenResources") &&
                Resolve(xrandr_, rr_get_output_info, "XRRGetOutputInfo") &&
                Resolve(xrandr_, rr_free_output_info, "XRRFreeOutputInfo") &&
                Resolve(xrandr_, rr_get_crtc_info, "XRRGetCrtcInfo") &&
                Resolve(xrandr_, rr_free_crtc_info, "XRRFreeCrtcInfo");
            Resolve(xrandr_, rr_query_extension, "XRRQueryExtension");
            Resolve(xrandr_, rr_select_input, "XRRSelectInput");
            Resolve(xrandr_, rr_update_configuration, "XRRUpdateConfiguration");
            Resolve(xrandr_, rr_get_screen_resources_current, "XRRGetScreenResourcesCurrent");
            has_randr_monitors =
                Resolve(xrandr_, rr_get_monitors, "XRRGetMonitors") &&
                Resolve(xrandr_, rr_free_monitors, "XRRFreeMonitors");
        }

        xcomposite_ = OpenDso("libXcomposite.so.1", "libXcomposite.so");
        if (xcomposite_) {
            has_composite =
                Resolve(xcomposite_, composite_query_extension, "XCompositeQueryExtension") &&
                Resolve(xcomposite_, composite_query_version, "XCompositeQueryVersion") &&
                Resolve(xcomposite_, composite_redirect_window, "XCompositeRedirectWindow") &&
                Resolve(xcomposite_, composite_unredirect_window, "XCompositeUnredirectWindow") &&
                Resolve(xcomposite_, composite_name_window_pixmap, "XCompositeNameWindowPixmap");
        }

        xfixes_ = OpenDso("libXfixes.so.3", "libXfixes.so");
        if (xfixes_) {
            has_fixes =
                Resolve(xfixes_, fixes_query_extension, "XFixesQueryExtension") &&
                Resolve(xfixes_, fixes_get_cursor_image, "XFixesGetCursorImage");
        }
    }

    void* xext_ = nullptr;
    void* xrandr_ = nullptr;
    void* xcomposite_ = nullptr;
    void* xfixes_ = nullptr;
};

// Serializes process-global XSetErrorHandler swaps so fallible Xlib requests
// never terminate the process when a window is destroyed or pixmap is stale.
class ScopedXErrorTrap final {
public:
    explicit ScopedXErrorTrap(Display* dpy)
        : dpy_(dpy), lock_(Mutex()) {
        ErrorFlag().store(0, std::memory_order_release);
        ActiveDisplay().store(dpy_, std::memory_order_release);
        prev_ = ::XSetErrorHandler(&OnError);
        PrevHandler().store(prev_, std::memory_order_release);
    }

    ~ScopedXErrorTrap() {
        Restore();
    }

    bool SyncAndCheck() {
        if (dpy_ && !restored_) {
            if (!has_synced_request_ || NextRequest(dpy_) != synced_next_request_) {
                ::XSync(dpy_, False);
                synced_next_request_ = NextRequest(dpy_);
                has_synced_request_ = true;
            }
        }
        return ErrorFlag().load(std::memory_order_acquire) != 0;
    }

    void ResetError() {
        had_error_ = false;
        ErrorFlag().store(0, std::memory_order_release);
    }

    bool triggered() const {
        return restored_ ? had_error_ : (ErrorFlag().load(std::memory_order_acquire) != 0);
    }

    bool SyncAndRestore() {
        if (!restored_) {
            if (dpy_ && (!has_synced_request_ || NextRequest(dpy_) != synced_next_request_)) {
                ::XSync(dpy_, False);
                synced_next_request_ = NextRequest(dpy_);
                has_synced_request_ = true;
            }
            ::XSetErrorHandler(prev_);
            ActiveDisplay().store(nullptr, std::memory_order_release);
            PrevHandler().store(nullptr, std::memory_order_release);
            had_error_ = ErrorFlag().load(std::memory_order_acquire) != 0;
            restored_ = true;
            if (lock_.owns_lock()) {
                lock_.unlock();
            }
        }
        return had_error_;
    }

    void Restore() {
        (void)SyncAndRestore();
    }

private:
    static std::mutex& Mutex() {
        static std::mutex mu;
        return mu;
    }
    static std::atomic<int>& ErrorFlag() {
        static std::atomic<int> code{0};
        return code;
    }
    static std::atomic<Display*>& ActiveDisplay() {
        static std::atomic<Display*> dpy{nullptr};
        return dpy;
    }
    static std::atomic<int (*)(Display*, XErrorEvent*)>& PrevHandler() {
        static std::atomic<int (*)(Display*, XErrorEvent*)> fn{nullptr};
        return fn;
    }
    static int OnError(Display* err_dpy, XErrorEvent* ev) {
        Display* expected = ActiveDisplay().load(std::memory_order_acquire);
        if (expected && err_dpy && err_dpy != expected) {
            if (auto prev = PrevHandler().load(std::memory_order_acquire)) {
                return prev(err_dpy, ev);
            }
            return 0;
        }
        if (ev) {
            ErrorFlag().store(ev->error_code ? ev->error_code : 1, std::memory_order_release);
        } else {
            ErrorFlag().store(1, std::memory_order_release);
        }
        return 0;
    }

    Display* dpy_ = nullptr;
    std::unique_lock<std::mutex> lock_;
    int (*prev_)(Display*, XErrorEvent*) = nullptr;
    unsigned long synced_next_request_ = 0;
    bool has_synced_request_ = false;
    bool had_error_ = false;
    bool restored_ = false;
};

struct DisplayGuard final {
    Display* dpy = nullptr;
    DisplayGuard() : dpy(::XOpenDisplay(nullptr)) {}
    ~DisplayGuard() {
        if (dpy) ::XCloseDisplay(dpy);
    }
    DisplayGuard(const DisplayGuard&) = delete;
    DisplayGuard& operator=(const DisplayGuard&) = delete;
};

struct X11ScreenInfo {
    std::intptr_t id = 0;
    std::string name;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool primary = false;
};

std::vector<X11ScreenInfo> QueryX11Screens(Display* dpy) {
    std::vector<X11ScreenInfo> result;
    if (!dpy) return result;
    const int def_screen = DefaultScreen(dpy);
    Window root = RootWindow(dpy, def_screen);
    const auto& api = X11ExtApi::Get();

    int rr_major = 0, rr_minor = 0;
    const bool randr_ok =
        api.has_randr && api.rr_query_version(dpy, &rr_major, &rr_minor) != 0 &&
        (rr_major > 1 || (rr_major == 1 && rr_minor >= 2));

    if (randr_ok && api.has_randr_monitors && (rr_major > 1 || (rr_major == 1 && rr_minor >= 5))) {
        int nmonitors = 0;
        CohavoraXRRMonitorInfo* monitors = nullptr;
        {
            ScopedXErrorTrap trap(dpy);
            monitors = api.rr_get_monitors(dpy, root, True, &nmonitors);
            if (trap.SyncAndCheck() && monitors) {
                api.rr_free_monitors(monitors);
                monitors = nullptr;
            }
        }
        if (monitors && nmonitors > 0) {
            for (int i = 0; i < nmonitors; ++i) {
                const auto& m = monitors[i];
                if (m.width <= 0 || m.height <= 0) continue;
                X11ScreenInfo info;
                info.x = m.x;
                info.y = m.y;
                info.width = m.width;
                info.height = m.height;
                info.primary = (m.primary != 0);
                if (m.name != None) {
                    char* atom_name = ::XGetAtomName(dpy, m.name);
                    if (atom_name) {
                        info.name = atom_name;
                        ::XFree(atom_name);
                    }
                }
                if (info.name.empty()) {
                    info.name = "screen-" + std::to_string(i + 1);
                }
                if (m.outputs && m.noutput > 0 && m.outputs[0] != None) {
                    info.id = static_cast<std::intptr_t>(m.outputs[0]);
                } else if (m.name != None) {
                    info.id = static_cast<std::intptr_t>(m.name);
                } else {
                    info.id = static_cast<std::intptr_t>(i + 1);
                }
                result.push_back(std::move(info));
            }
            api.rr_free_monitors(monitors);
        } else if (monitors) {
            api.rr_free_monitors(monitors);
        }
    }

    if (result.empty() && randr_ok) {
        CohavoraXRRScreenResources* res = nullptr;
        {
            ScopedXErrorTrap trap(dpy);
            res = api.rr_get_screen_resources_current
                ? api.rr_get_screen_resources_current(dpy, root)
                : api.rr_get_screen_resources(dpy, root);
            if (trap.SyncAndCheck() && res) {
                api.rr_free_screen_resources(res);
                res = nullptr;
            }
        }
        if (res) {
            for (int i = 0; i < res->noutput; ++i) {
                RROutput out_id = res->outputs[i];
                CohavoraXRROutputInfo* out_info = api.rr_get_output_info(dpy, res, out_id);
                if (!out_info) continue;
                if (out_info->connection == kRRConnected && out_info->crtc != None) {
                    CohavoraXRRCrtcInfo* crtc = api.rr_get_crtc_info(dpy, res, out_info->crtc);
                    if (crtc && crtc->width > 0 && crtc->height > 0) {
                        X11ScreenInfo info;
                        info.id = static_cast<std::intptr_t>(out_id);
                        info.name = (out_info->name && out_info->nameLen > 0)
                            ? std::string(out_info->name, static_cast<std::size_t>(out_info->nameLen))
                            : ("screen-" + std::to_string(result.size() + 1));
                        info.x = crtc->x;
                        info.y = crtc->y;
                        info.width = static_cast<int>(crtc->width);
                        info.height = static_cast<int>(crtc->height);
                        info.primary = result.empty();
                        result.push_back(std::move(info));
                    }
                    if (crtc) api.rr_free_crtc_info(crtc);
                }
                api.rr_free_output_info(out_info);
            }
            api.rr_free_screen_resources(res);
        }
    }

    if (result.empty()) {
        int sw = DisplayWidth(dpy, def_screen);
        int sh = DisplayHeight(dpy, def_screen);
        XWindowAttributes root_attr{};
        {
            ScopedXErrorTrap trap(dpy);
            if (::XGetWindowAttributes(dpy, root, &root_attr) != 0 &&
                !trap.SyncAndCheck() && root_attr.width > 0 && root_attr.height > 0) {
                sw = root_attr.width;
                sh = root_attr.height;
            }
        }
        if (sw > 0 && sh > 0) {
            result.push_back({1, "screen-1", 0, 0, sw, sh, true});
        }
    }
    return result;
}

std::string ReadWindowPropertyString(Display* dpy, Window win, Atom prop, Atom utf8_atom) {
    if (!dpy || win == None || prop == None) return {};
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char* data = nullptr;
    int rc = BadValue;
    {
        ScopedXErrorTrap trap(dpy);
        rc = ::XGetWindowProperty(
            dpy, win, prop, 0, 1024, False, AnyPropertyType,
            &actual_type, &actual_format, &nitems, &bytes_after, &data);
        if (trap.SyncAndCheck()) rc = BadWindow;
    }
    std::string out;
    if (rc == Success && data && nitems > 0 && actual_format == 8 &&
        (actual_type == utf8_atom || actual_type == XA_STRING)) {
        out.assign(reinterpret_cast<const char*>(data), static_cast<std::size_t>(nitems));
        while (!out.empty() && out.back() == '\0') out.pop_back();
    }
    if (data) ::XFree(data);
    return out;
}

std::string ReadWindowTitle(Display* dpy, Window win, Atom net_wm_name, Atom utf8_atom) {
    std::string title = ReadWindowPropertyString(dpy, win, net_wm_name, utf8_atom);
    if (!title.empty()) return title;
    title = ReadWindowPropertyString(dpy, win, XA_WM_NAME, utf8_atom);
    if (!title.empty()) return title;
    std::ostringstream oss;
    oss << "Window 0x" << std::hex << static_cast<unsigned long>(win);
    return oss.str();
}

bool ShouldSkipWindowType(Display* dpy, Window win, Atom net_wm_window_type,
                          Atom type_desktop, Atom type_dock) {
    if (net_wm_window_type == None) return false;
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long nitems = 0;
    unsigned long bytes_after = 0;
    unsigned char* data = nullptr;
    int rc = BadValue;
    {
        ScopedXErrorTrap trap(dpy);
        rc = ::XGetWindowProperty(
            dpy, win, net_wm_window_type, 0, 16, False, XA_ATOM,
            &actual_type, &actual_format, &nitems, &bytes_after, &data);
        if (trap.SyncAndCheck()) rc = BadWindow;
    }
    bool skip = false;
    if (rc == Success && data && actual_type == XA_ATOM && actual_format == 32) {
        const auto* atoms = reinterpret_cast<const Atom*>(data);
        for (unsigned long i = 0; i < nitems; ++i) {
            if ((type_desktop != None && atoms[i] == type_desktop) ||
                (type_dock != None && atoms[i] == type_dock)) {
                skip = true;
                break;
            }
        }
    }
    if (data) ::XFree(data);
    return skip;
}

bool QueryWindowGeometry(Display* dpy, Window win, int& abs_x, int& abs_y, int& width, int& height) {
    if (!dpy || win == None) return false;
    Window root = RootWindow(dpy, DefaultScreen(dpy));
    XWindowAttributes attr{};
    Window child = None;
    ScopedXErrorTrap trap(dpy);
    if (!::XGetWindowAttributes(dpy, win, &attr) || trap.SyncAndCheck()) {
        return false;
    }
    if (attr.map_state != IsViewable || attr.c_class != InputOutput ||
        attr.width < 2 || attr.height < 2 || attr.width > 16384 || attr.height > 16384) {
        return false;
    }
    trap.ResetError();
    if (!::XTranslateCoordinates(dpy, win, root, 0, 0, &abs_x, &abs_y, &child) ||
        trap.SyncAndCheck()) {
        return false;
    }
    width = attr.width;
    height = attr.height;
    return true;
}

std::string FindEnclosingScreenName(Display* dpy, int x, int y, int width, int height) {
    const auto screens = QueryX11Screens(dpy);
    if (screens.empty()) return "screen-1";
    const int cx = x + width / 2;
    const int cy = y + height / 2;
    for (const auto& s : screens) {
        if (cx >= s.x && cx < s.x + s.width && cy >= s.y && cy < s.y + s.height) {
            return s.name;
        }
    }
    return screens.front().name;
}

ScreenBindingStatus RejectBinding(const char* reason) {
    g_x11_binding_failures.fetch_add(1, std::memory_order_relaxed);
    g_x11_binding_failure_reason.store(reason, std::memory_order_relaxed);
    return ScreenBindingStatus::Unavailable;
}

void OverlayXFixesCursor(Display* dpy, bool fixes_supported, int origin_x, int origin_y,
                         int width, int height, std::uint8_t* bgra, int stride_bytes) {
    const auto& api = X11ExtApi::Get();
    if (!fixes_supported || !api.has_fixes) return;

    XFixesCursorImage* cursor = nullptr;
    {
        ScopedXErrorTrap trap(dpy);
        cursor = api.fixes_get_cursor_image(dpy);
        if (trap.SyncAndCheck() && cursor) {
            ::XFree(cursor);
            cursor = nullptr;
        }
    }
    if (!cursor || !cursor->pixels || cursor->width == 0 || cursor->height == 0) {
        if (cursor) ::XFree(cursor);
        return;
    }

    const int dst_x0 = static_cast<int>(cursor->x) - static_cast<int>(cursor->xhot) - origin_x;
    const int dst_y0 = static_cast<int>(cursor->y) - static_cast<int>(cursor->yhot) - origin_y;
    const int cw = static_cast<int>(cursor->width);
    const int ch = static_cast<int>(cursor->height);

    for (int cy = 0; cy < ch; ++cy) {
        const int dy = dst_y0 + cy;
        if (dy < 0 || dy >= height) continue;
        std::uint8_t* row = bgra + dy * stride_bytes;
        for (int cx = 0; cx < cw; ++cx) {
            const int dx = dst_x0 + cx;
            if (dx < 0 || dx >= width) continue;
            const std::uint32_t argb = static_cast<std::uint32_t>(cursor->pixels[cy * cw + cx]);
            const std::uint32_t a = (argb >> 24) & 0xFFu;
            if (a == 0) continue;
            const std::uint32_t sr = (argb >> 16) & 0xFFu;
            const std::uint32_t sg = (argb >> 8) & 0xFFu;
            const std::uint32_t sb = argb & 0xFFu;
            std::uint8_t* px = row + dx * 4;
            if (a == 255) {
                px[0] = static_cast<std::uint8_t>(sb);
                px[1] = static_cast<std::uint8_t>(sg);
                px[2] = static_cast<std::uint8_t>(sr);
                px[3] = 255;
            } else {
                const std::uint32_t inv_a = 255u - a;
                px[0] = static_cast<std::uint8_t>((sb * 255u + px[0] * inv_a) / 255u);
                px[1] = static_cast<std::uint8_t>((sg * 255u + px[1] * inv_a) / 255u);
                px[2] = static_cast<std::uint8_t>((sr * 255u + px[2] * inv_a) / 255u);
                px[3] = 255;
            }
        }
    }
    ::XFree(cursor);
}

int MaskShift(unsigned long mask) {
    if (mask == 0) return 0;
    int shift = 0;
    while ((mask & 1UL) == 0UL) {
        mask >>= 1;
        ++shift;
    }
    return shift;
}

void CopyXImageToBgra(XImage* img, int width, int height, std::vector<std::uint8_t>& bgra_out) {
    bgra_out.resize(static_cast<std::size_t>(width) * height * 4);
    const std::size_t dst_stride = static_cast<std::size_t>(width) * 4;
    const auto* src_data = reinterpret_cast<const std::uint8_t*>(img->data);
    if (img->bits_per_pixel == 32 && img->byte_order == LSBFirst) {
        if (img->red_mask == 0x00FF0000UL && img->green_mask == 0x0000FF00UL &&
            img->blue_mask == 0x000000FFUL) {
            for (int y = 0; y < height; ++y) {
                std::memcpy(bgra_out.data() + static_cast<std::size_t>(y) * dst_stride,
                            src_data + static_cast<std::size_t>(y) * img->bytes_per_line,
                            dst_stride);
            }
            return;
        }
        if (img->red_mask == 0x000000FFUL && img->green_mask == 0x0000FF00UL &&
            img->blue_mask == 0x00FF0000UL) {
            for (int y = 0; y < height; ++y) {
                const auto* srow = src_data + static_cast<std::size_t>(y) * img->bytes_per_line;
                auto* drow = bgra_out.data() + static_cast<std::size_t>(y) * dst_stride;
                for (int x = 0; x < width; ++x) {
                    drow[x * 4 + 0] = srow[x * 4 + 2];
                    drow[x * 4 + 1] = srow[x * 4 + 1];
                    drow[x * 4 + 2] = srow[x * 4 + 0];
                    drow[x * 4 + 3] = 255;
                }
            }
            return;
        }
    }

    const int rs = MaskShift(img->red_mask);
    const int gs = MaskShift(img->green_mask);
    const int bs = MaskShift(img->blue_mask);
    for (int y = 0; y < height; ++y) {
        auto* drow = bgra_out.data() + static_cast<std::size_t>(y) * dst_stride;
        for (int x = 0; x < width; ++x) {
            const unsigned long px = XGetPixel(img, x, y);
            drow[x * 4 + 0] = static_cast<std::uint8_t>((px & img->blue_mask) >> bs);
            drow[x * 4 + 1] = static_cast<std::uint8_t>((px & img->green_mask) >> gs);
            drow[x * 4 + 2] = static_cast<std::uint8_t>((px & img->red_mask) >> rs);
            drow[x * 4 + 3] = 255;
        }
    }
}

VideoFrame ConvertBgraToScaledI420(const std::uint8_t* bgra, int width, int height,
                                   ScreenShareQuality quality, std::uint64_t revision,
                                   ScreenShareFrameProfile& out_profile) {
    if (width < 2 || height < 2 || width > 16384 || height > 16384) {
        throw std::runtime_error("x11_capture_dimensions_invalid");
    }
    const auto profile = ResolveScreenShareProfile(width, height, quality, revision);
    if (!profile) {
        throw std::runtime_error("capture_profile_unsupported");
    }
    out_profile = *profile;

    auto input = VideoFrame::create(width, height, VideoBufferType::I420);
    auto planes = input.planeInfos();
    if (libyuv::ARGBToI420(
            bgra, width * 4,
            reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride,
            reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride,
            reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride,
            width, height) != 0) {
        throw std::runtime_error("capture_conversion_failed");
    }

    if (profile->width != width || profile->height != height) {
        auto scaled = VideoFrame::create(profile->width, profile->height, VideoBufferType::I420);
        auto out_planes = scaled.planeInfos();
        planes = input.planeInfos();
        if (libyuv::I420Scale(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), planes[0].stride,
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), planes[1].stride,
                reinterpret_cast<const std::uint8_t*>(planes[2].data_ptr), planes[2].stride,
                width, height,
                reinterpret_cast<std::uint8_t*>(out_planes[0].data_ptr), out_planes[0].stride,
                reinterpret_cast<std::uint8_t*>(out_planes[1].data_ptr), out_planes[1].stride,
                reinterpret_cast<std::uint8_t*>(out_planes[2].data_ptr), out_planes[2].stride,
                scaled.width(), scaled.height(),
                libyuv::kFilterBox) != 0) {
            throw std::runtime_error("capture_scaling_failed");
        }
        return scaled;
    }
    return input;
}

struct ShmSurface final {
    Display* dpy = nullptr;
    XImage* image = nullptr;
    XShmSegmentInfo seg{};
    int width = 0;
    int height = 0;
    int depth = 0;
    bool attached = false;

    ~ShmSurface() { Destroy(); }

    bool Ensure(Display* target_dpy, Visual* visual, int target_depth, int w, int h) {
        if (dpy == target_dpy && attached && width == w && height == h && depth == target_depth) {
            return true;
        }
        Destroy();
        const auto& api = X11ExtApi::Get();
        if (!api.has_shm || !target_dpy || w < 2 || h < 2 || target_depth <= 0) return false;
        int major = 0, minor = 0;
        Bool pixmaps = False;
        if (!api.shm_query_extension(target_dpy) ||
            !api.shm_query_version(target_dpy, &major, &minor, &pixmaps)) {
            return false;
        }
        seg = {};
        seg.shmid = -1;
        seg.shmaddr = reinterpret_cast<char*>(-1);
        image = api.shm_create_image(target_dpy, visual, static_cast<unsigned int>(target_depth),
                                     ZPixmap, nullptr, &seg,
                                     static_cast<unsigned int>(w), static_cast<unsigned int>(h));
        if (!image || image->bytes_per_line <= 0) {
            Destroy();
            return false;
        }
        const std::size_t bytes =
            static_cast<std::size_t>(image->bytes_per_line) * static_cast<std::size_t>(image->height);
        seg.shmid = ::shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
        if (seg.shmid < 0) {
            Destroy();
            return false;
        }
        void* addr = ::shmat(seg.shmid, nullptr, 0);
        if (addr == reinterpret_cast<void*>(-1)) {
            ::shmctl(seg.shmid, IPC_RMID, nullptr);
            seg.shmid = -1;
            Destroy();
            return false;
        }
        seg.shmaddr = static_cast<char*>(addr);
        seg.readOnly = False;
        image->data = seg.shmaddr;

        bool attach_ok = false;
        {
            ScopedXErrorTrap trap(target_dpy);
            attach_ok = api.shm_attach(target_dpy, &seg) != 0;
            if (trap.SyncAndCheck()) attach_ok = false;
        }
        // Mark the kernel SHM segment for removal right after attach so even an
        // unexpected process crash never leaks /dev/shm segments.
        ::shmctl(seg.shmid, IPC_RMID, nullptr);
        if (!attach_ok) {
            ::shmdt(seg.shmaddr);
            seg.shmaddr = reinterpret_cast<char*>(-1);
            seg.shmid = -1;
            Destroy();
            return false;
        }
        dpy = target_dpy;
        width = w;
        height = h;
        depth = target_depth;
        attached = true;
        return true;
    }

    void Destroy() {
        const auto& api = X11ExtApi::Get();
        if (attached && dpy && api.has_shm) {
            ScopedXErrorTrap trap(dpy);
            api.shm_detach(dpy, &seg);
            trap.SyncAndCheck();
        }
        attached = false;
        if (image) {
            image->data = nullptr;
            XDestroyImage(image);
            image = nullptr;
        }
        if (seg.shmaddr && seg.shmaddr != reinterpret_cast<char*>(-1)) {
            ::shmdt(seg.shmaddr);
        }
        seg = {};
        seg.shmid = -1;
        seg.shmaddr = reinterpret_cast<char*>(-1);
        dpy = nullptr;
        width = height = depth = 0;
    }
};

} // namespace

struct X11DesktopCapture::Run final {
    Run(DesktopSource src, FrameCallback frame_cb, EndCallback end_cb, StatusCallback status_cb,
        ScreenShareQuality q, std::uint64_t rev, QualityCallback q_cb)
        : source(std::move(src)), frame(std::move(frame_cb)), ended(std::move(end_cb)),
          status(std::move(status_cb)), quality(q), revision(rev),
          quality_callback(std::move(q_cb)) {}

    void Stop() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            accepting = false;
        }
        cv.notify_all();
    }

    void SetQuality(ScreenShareQuality q, std::uint64_t rev, QualityCallback cb) {
        std::lock_guard lock(mutex);
        quality = q;
        revision = rev;
        quality_callback = std::move(cb);
        cv.notify_all();
    }

    void Main() noexcept {
        Display* dpy = ::XOpenDisplay(nullptr);
        if (!dpy) {
            NotifyTerminal(DesktopCapturePhase::Failed, "x11_display_unavailable");
            return;
        }

        const auto& api = X11ExtApi::Get();
        Window composite_redirected_win = None;
        bool composite_available = false;
        if (source.kind == DesktopSourceKind::Window && api.has_composite) {
            int ev_base = 0, err_base = 0, major = 0, minor = 0;
            if (api.composite_query_extension(dpy, &ev_base, &err_base) &&
                api.composite_query_version(dpy, &major, &minor) != 0 &&
                (major > 0 || minor >= 2)) {
                Window target = static_cast<Window>(source.id);
                ScopedXErrorTrap trap(dpy);
                api.composite_redirect_window(dpy, target, CompositeRedirectAutomatic);
                if (!trap.SyncAndCheck()) {
                    composite_redirected_win = target;
                    composite_available = true;
                }
            }
        }

        auto cleanup_display = [&]() {
            if (composite_redirected_win != None && api.has_composite) {
                ScopedXErrorTrap trap(dpy);
                api.composite_unredirect_window(dpy, composite_redirected_win, CompositeRedirectAutomatic);
                trap.SyncAndCheck();
                composite_redirected_win = None;
            }
            ::XCloseDisplay(dpy);
        };

        const auto root = RootWindow(dpy, DefaultScreen(dpy));
        int randr_event_base = -1;
        bool has_randr_events = false;
        std::vector<X11ScreenInfo> cached_screens;

        auto find_target_screen = [&](const std::vector<X11ScreenInfo>& screens,
                                      X11ScreenInfo& out) -> bool {
            if (source.id == 0) {
                if (screens.empty()) return false;
                out = screens.front();
                return true;
            }
            for (const auto& s : screens) {
                if (s.id == source.id) {
                    out = s;
                    return true;
                }
            }
            return false;
        };

        // Validate source once up front so Ready reflects an actually capturable target.
        X11ScreenInfo initial_screen{};
        int win_x = 0, win_y = 0, win_w = 0, win_h = 0;
        if (source.kind == DesktopSourceKind::Screen) {
            {
                ScopedXErrorTrap trap(dpy);
                ::XSelectInput(dpy, root, StructureNotifyMask);
                trap.SyncAndCheck();
            }
            if (api.has_randr && api.rr_query_extension && api.rr_select_input) {
                int ev_base = 0, err_base = 0;
                int rr_major = 0, rr_minor = 0;
                if (api.rr_query_extension(dpy, &ev_base, &err_base) &&
                    api.rr_query_version(dpy, &rr_major, &rr_minor) != 0) {
                    int rr_mask = kRRScreenChangeNotifyMask;
                    if (rr_major > 1 || (rr_major == 1 && rr_minor >= 2)) {
                        rr_mask |= kRRCrtcChangeNotifyMask | kRROutputChangeNotifyMask;
                    }
                    ScopedXErrorTrap trap(dpy);
                    api.rr_select_input(dpy, root, rr_mask);
                    if (!trap.SyncAndCheck()) {
                        randr_event_base = ev_base;
                        has_randr_events = true;
                    }
                }
            }

            cached_screens = QueryX11Screens(dpy);
            const bool found = find_target_screen(cached_screens, initial_screen);
            if (!found || initial_screen.width < 2 || initial_screen.height < 2) {
                cleanup_display();
                NotifyTerminal(DesktopCapturePhase::Failed, "x11_screen_unavailable");
                return;
            }
        } else {
            Window target = static_cast<Window>(source.id);
            if (!QueryWindowGeometry(dpy, target, win_x, win_y, win_w, win_h)) {
                cleanup_display();
                NotifyTerminal(DesktopCapturePhase::Failed, "x11_window_unavailable");
                return;
            }
        }

        if (!NotifyReady()) {
            cleanup_display();
            return;
        }

        ShmSurface shm;
        bool shm_disabled = false;
        std::vector<std::uint8_t> bgra;
        struct StaticBufferReleaseGuard {
            std::vector<std::uint8_t>& bgra_ref;
            Run* run_ptr;
            ~StaticBufferReleaseGuard() {
                std::vector<std::uint8_t>{}.swap(bgra_ref);
                std::vector<std::uint8_t>{}.swap(run_ptr->prev_bgra);
                run_ptr->prev_w = 0;
                run_ptr->prev_h = 0;
                run_ptr->last_emitted_frame.reset();
                run_ptr->last_emitted_profile.reset();
                run_ptr->static_policy.Reset();
            }
        } buffer_release_guard{bgra, this};
        bool has_xfixes_cursor = false;
        if (api.has_fixes) {
            int fixes_ev_base = 0, fixes_err_base = 0;
            has_xfixes_cursor = api.fixes_query_extension(dpy, &fixes_ev_base, &fixes_err_base) != 0;
        }

        while (true) {
            ScreenShareQuality req_quality;
            std::uint64_t req_rev = 0;
            QualityCallback q_cb;
            {
                std::lock_guard lock(mutex);
                if (stopping) break;
                req_quality = quality;
                req_rev = revision;
                q_cb = quality_callback;
            }
            const auto tick_start = Clock::now();
            const int fps = std::clamp(req_quality.fps, 1, 60);
            const auto frame_interval = std::chrono::milliseconds(1000 / fps);

            int cap_x = 0, cap_y = 0, cap_w = 0, cap_h = 0;
            int cap_depth = DefaultDepth(dpy, DefaultScreen(dpy));
            Visual* cap_visual = DefaultVisual(dpy, DefaultScreen(dpy));
            Drawable drawable = root;
            Pixmap comp_pixmap = None;
            bool is_screen = (source.kind == DesktopSourceKind::Screen);

            if (is_screen) {
                bool topology_dirty = false;
                while (::XPending(dpy) > 0) {
                    XEvent ev{};
                    ::XNextEvent(dpy, &ev);
                    if (ev.type == ConfigureNotify) {
                        if (ev.xconfigure.window == root || ev.xconfigure.event == root) {
                            if (api.rr_update_configuration) {
                                api.rr_update_configuration(&ev);
                            }
                            topology_dirty = true;
                        }
                    } else if (has_randr_events && randr_event_base >= 0) {
                        const int rr_ev = ev.type - randr_event_base;
                        if (rr_ev == kRRScreenChangeNotify || rr_ev == kRRNotify) {
                            if (api.rr_update_configuration) {
                                api.rr_update_configuration(&ev);
                            }
                            topology_dirty = true;
                        }
                    }
                }
                if (topology_dirty) {
                    cached_screens = QueryX11Screens(dpy);
                }
                X11ScreenInfo target_screen{};
                const bool found = find_target_screen(cached_screens, target_screen);
                if (!found || target_screen.width < 2 || target_screen.height < 2) {
                    shm.Destroy();
                    cleanup_display();
                    NotifyEnded("x11_screen_lost");
                    return;
                }
                cap_x = target_screen.x;
                cap_y = target_screen.y;
                cap_w = target_screen.width;
                cap_h = target_screen.height;
            } else {
                Window target = static_cast<Window>(source.id);
                XWindowAttributes attr{};
                Window child = None;
                bool ok = false;
                {
                    ScopedXErrorTrap trap(dpy);
                    ok = ::XGetWindowAttributes(dpy, target, &attr) != 0 &&
                         ::XTranslateCoordinates(dpy, target, root, 0, 0, &win_x, &win_y, &child) != 0;
                    if (trap.SyncAndCheck()) ok = false;
                }
                if (!ok || attr.map_state != IsViewable || attr.c_class != InputOutput ||
                    attr.width < 2 || attr.height < 2) {
                    shm.Destroy();
                    cleanup_display();
                    NotifyEnded("x11_window_closed");
                    return;
                }
                cap_x = 0;
                cap_y = 0;
                cap_w = attr.width;
                cap_h = attr.height;
                cap_depth = attr.depth;
                cap_visual = attr.visual ? attr.visual : DefaultVisual(dpy, DefaultScreen(dpy));
                drawable = target;
            }

            bool captured = false;
            const bool was_shm_disabled = shm_disabled;
            const char* used_backend = "x11_xgetimage_cpu";

            if (!shm_disabled && shm.Ensure(dpy, cap_visual, cap_depth, cap_w, cap_h)) {
                bool shm_ok = false;
                {
                    ScopedXErrorTrap trap(dpy);
                    const Bool ok = api.shm_get_image(dpy, drawable, shm.image, cap_x, cap_y, AllPlanes);
                    shm_ok = !trap.SyncAndRestore() && ok;
                }
                if (shm_ok) {
                    CopyXImageToBgra(shm.image, cap_w, cap_h, bgra);
                    captured = true;
                    used_backend = is_screen
                        ? "x11_xshm_cpu"
                        : (composite_available ? "x11_xcomposite_xshm_cpu" : "x11_window_xshm_cpu");
                } else if (is_screen) {
                    shm_disabled = true;
                }
            }

            if (!captured) {
                XImage* img = nullptr;
                {
                    ScopedXErrorTrap trap(dpy);
                    img = ::XGetImage(dpy, drawable, cap_x, cap_y,
                                      static_cast<unsigned int>(cap_w),
                                      static_cast<unsigned int>(cap_h),
                                      AllPlanes, ZPixmap);
                    if (trap.SyncAndRestore() && img) {
                        XDestroyImage(img);
                        img = nullptr;
                    }
                }
                if (img) {
                    CopyXImageToBgra(img, cap_w, cap_h, bgra);
                    XDestroyImage(img);
                    captured = true;
                    used_backend = is_screen
                        ? "x11_xgetimage_cpu"
                        : (composite_available ? "x11_xcomposite_xgetimage_cpu" : "x11_window_xgetimage_cpu");
                }
            }

            // Secondary fallback for occluded/off-screen windows under compositors
            // where direct XGetImage(window) fails with BadMatch.
            if (!captured && !is_screen && composite_available) {
                Window target = static_cast<Window>(source.id);
                {
                    ScopedXErrorTrap trap(dpy);
                    comp_pixmap = api.composite_name_window_pixmap(dpy, target);
                    if (trap.SyncAndCheck()) comp_pixmap = None;
                }
                if (comp_pixmap != None) {
                    Window pm_root = None;
                    int pm_x = 0, pm_y = 0;
                    unsigned int pm_w = 0, pm_h = 0, pm_bw = 0, pm_depth = 0;
                    ScopedXErrorTrap trap(dpy);
                    if (::XGetGeometry(dpy, comp_pixmap, &pm_root, &pm_x, &pm_y,
                                       &pm_w, &pm_h, &pm_bw, &pm_depth) &&
                        !trap.SyncAndCheck() && pm_w >= 2 && pm_h >= 2) {
                        trap.ResetError();
                        XImage* pimg = ::XGetImage(dpy, comp_pixmap, 0, 0, pm_w, pm_h, AllPlanes, ZPixmap);
                        if (trap.SyncAndRestore() && pimg) {
                            XDestroyImage(pimg);
                            pimg = nullptr;
                        }
                        if (pimg) {
                            cap_w = static_cast<int>(pm_w);
                            cap_h = static_cast<int>(pm_h);
                            CopyXImageToBgra(pimg, cap_w, cap_h, bgra);
                            XDestroyImage(pimg);
                            captured = true;
                            used_backend = "x11_xcomposite_pixmap_cpu";
                        }
                    }
                }
            }

            if (comp_pixmap != None) {
                ::XFreePixmap(dpy, comp_pixmap);
                comp_pixmap = None;
            }

            if (captured) {
                const int origin_x = is_screen ? cap_x : win_x;
                const int origin_y = is_screen ? cap_y : win_y;
                OverlayXFixesCursor(dpy, has_xfixes_cursor, origin_x, origin_y, cap_w, cap_h,
                                    bgra.data(), cap_w * 4);
                try {
                    const auto resolved_profile =
                        ResolveScreenShareProfile(cap_w, cap_h, req_quality, req_rev);
                    if (!resolved_profile) {
                        throw std::runtime_error("x11 screen profile unsupported");
                    }
                    const bool profile_changed =
                        !last_emitted_profile || *last_emitted_profile != *resolved_profile;
                    const bool has_damage =
                        cohavora::core::screen_share::CompareAndUpdateBgraFrame(
                            bgra.data(), cap_w * 4, cap_w, cap_h,
                            prev_bgra, prev_w, prev_h);
                    const std::int64_t now_us = std::chrono::duration_cast<std::chrono::microseconds>(
                        Clock::now().time_since_epoch()).count();
                    const auto decision =
                        static_policy.Evaluate(now_us, has_damage, profile_changed);
                    if (decision.should_emit) {
                        if (decision.is_repeat_frame && last_emitted_frame && !profile_changed) {
                            VideoFrame repeat = *last_emitted_frame;
                            repeat.setIsRepeatFrame(true);
                            if (Deliver(repeat, *resolved_profile, q_cb)) {
                                g_x11_backend.store(used_backend, std::memory_order_relaxed);
                                g_x11_frames.fetch_add(1, std::memory_order_relaxed);
                            }
                        } else {
                            ScreenShareFrameProfile profile;
                            auto i420 = ConvertBgraToScaledI420(bgra.data(), cap_w, cap_h,
                                                                req_quality, req_rev, profile);
                            i420.setIsRepeatFrame(decision.is_repeat_frame);
                            last_emitted_frame = i420;
                            last_emitted_profile = profile;
                            if (Deliver(i420, profile, q_cb)) {
                                g_x11_backend.store(used_backend, std::memory_order_relaxed);
                                g_x11_frames.fetch_add(1, std::memory_order_relaxed);
                            }
                        }
                    }
                } catch (...) {
                    g_x11_failures.fetch_add(1, std::memory_order_relaxed);
                    g_x11_failure_reason.store("x11_conversion_failed", std::memory_order_relaxed);
                }
            } else if (!is_screen) {
                // Window might have become unmapped or occluded without Composite.
                shm.Destroy();
                cleanup_display();
                NotifyEnded("x11_window_capture_failed");
                return;
            } else {
                // Refresh monitor topology immediately when both XShmGetImage and
                // XGetImage fail so hot-unplugged displays exit cleanly and
                // mid-frame resolution shrinks update cached geometry without
                // permanently disabling MIT-SHM.
                cached_screens = QueryX11Screens(dpy);
                X11ScreenInfo refreshed_screen{};
                if (!find_target_screen(cached_screens, refreshed_screen) ||
                    refreshed_screen.width < 2 || refreshed_screen.height < 2) {
                    shm.Destroy();
                    cleanup_display();
                    NotifyEnded("x11_screen_lost");
                    return;
                }
                if (refreshed_screen.x != cap_x || refreshed_screen.y != cap_y ||
                    refreshed_screen.width != cap_w || refreshed_screen.height != cap_h) {
                    shm_disabled = was_shm_disabled;
                }
                g_x11_failures.fetch_add(1, std::memory_order_relaxed);
                g_x11_failure_reason.store("x11_capture_frame_failed", std::memory_order_relaxed);
            }

            std::unique_lock lock(mutex);
            if (stopping) break;
            cv.wait_until(lock, tick_start + frame_interval, [this] { return stopping; });
            if (stopping) break;
        }

        shm.Destroy();
        cleanup_display();
    }

private:
    bool NotifyReady() {
        StatusCallback cb;
        {
            std::lock_guard lock(mutex);
            if (stopping || !accepting) return false;
            cb = status;
        }
        if (cb) cb(DesktopCapturePhase::Ready);
        return true;
    }

    void NotifyTerminal(DesktopCapturePhase terminal, const char* reason) {
        g_x11_failures.fetch_add(1, std::memory_order_relaxed);
        g_x11_failure_reason.store(reason, std::memory_order_relaxed);
        StatusCallback st_cb;
        EndCallback end_cb;
        {
            std::lock_guard lock(mutex);
            if (stopping || !accepting) return;
            accepting = false;
            st_cb = std::move(status);
            end_cb = std::move(ended);
        }
        if (st_cb) st_cb(terminal);
        if (end_cb) end_cb();
    }

    void NotifyEnded(const char* reason) {
        g_x11_failures.fetch_add(1, std::memory_order_relaxed);
        g_x11_failure_reason.store(reason, std::memory_order_relaxed);
        EndCallback end_cb;
        {
            std::lock_guard lock(mutex);
            if (stopping || !accepting) return;
            accepting = false;
            end_cb = std::move(ended);
        }
        if (end_cb) end_cb();
    }

    bool Deliver(const VideoFrame& i420, const ScreenShareFrameProfile& profile,
                 const QualityCallback& q_cb) {
        FrameCallback f_cb;
        {
            std::lock_guard lock(mutex);
            if (stopping || !accepting) return false;
            f_cb = frame;
        }
        if (f_cb) f_cb(i420);
        {
            std::lock_guard lock(mutex);
            if (stopping || !accepting) return false;
        }
        if (q_cb) q_cb(profile);
        return true;
    }

    DesktopSource source;
    FrameCallback frame;
    EndCallback ended;
    StatusCallback status;
    std::mutex mutex;
    std::condition_variable cv;
    bool stopping = false;
    bool accepting = true;
    ScreenShareQuality quality;
    std::uint64_t revision = 0;
    QualityCallback quality_callback;
    cohavora::core::screen_share::ScreenShareStaticFramePolicy static_policy;
    std::vector<std::uint8_t> prev_bgra;
    int prev_w = 0;
    int prev_h = 0;
    std::optional<VideoFrame> last_emitted_frame;
    std::optional<ScreenShareFrameProfile> last_emitted_profile;
};

X11DesktopCapture::X11DesktopCapture() = default;
X11DesktopCapture::~X11DesktopCapture() { Stop(); }

void X11DesktopCapture::Start(DesktopSource source, FrameCallback frame, EndCallback ended) {
    StartWithStatus(std::move(source), std::move(frame), std::move(ended), {});
}

void X11DesktopCapture::StartWithStatus(DesktopSource source, FrameCallback frame, EndCallback ended,
                                        StatusCallback status) {
    Stop();
    std::lock_guard lock(mutex_);
    auto run = std::make_shared<Run>(
        std::move(source), std::move(frame), std::move(ended), std::move(status),
        quality_, revision_, quality_callback_);
    run_ = run;
    worker_ = std::thread([run] { run->Main(); });
}

void X11DesktopCapture::Stop() {
    std::thread worker;
    {
        std::lock_guard lock(mutex_);
        if (run_) run_->Stop();
        worker = std::move(worker_);
        run_.reset();
    }
    if (worker.joinable()) worker.join();
}

bool X11DesktopCapture::SetQuality(ScreenShareQuality quality, std::uint64_t revision,
                                   QualityCallback applied) {
    if (!quality.valid()) return false;
    std::lock_guard lock(mutex_);
    quality_ = quality;
    revision_ = revision;
    quality_callback_ = std::move(applied);
    if (run_) {
        run_->SetQuality(quality_, revision_, quality_callback_);
    }
    return true;
}

bool X11CaptureSupported() {
    return HasEnvVar("DISPLAY");
}

std::vector<DesktopSource> EnumerateX11DesktopSources() {
    std::vector<DesktopSource> sources;
    if (!X11CaptureSupported()) return sources;
    DisplayGuard guard;
    if (!guard.dpy) return sources;
    Display* dpy = guard.dpy;

    for (const auto& s : QueryX11Screens(dpy)) {
        sources.push_back({DesktopSourceKind::Screen, s.id, s.name});
    }

    Window root = RootWindow(dpy, DefaultScreen(dpy));
    Atom net_client_stacking = ::XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", True);
    Atom net_client_list = ::XInternAtom(dpy, "_NET_CLIENT_LIST", True);
    Atom net_wm_name = ::XInternAtom(dpy, "_NET_WM_NAME", True);
    Atom utf8_atom = ::XInternAtom(dpy, "UTF8_STRING", True);
    Atom net_wm_window_type = ::XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", True);
    Atom type_desktop = ::XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", True);
    Atom type_dock = ::XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", True);

    std::vector<Window> candidates;
    auto read_client_list = [&](Atom prop) -> bool {
        if (prop == None) return false;
        Atom actual_type = None;
        int actual_format = 0;
        unsigned long nitems = 0;
        unsigned long bytes_after = 0;
        unsigned char* data = nullptr;
        int rc = BadValue;
        {
            ScopedXErrorTrap trap(dpy);
            rc = ::XGetWindowProperty(
                dpy, root, prop, 0, 4096, False, XA_WINDOW,
                &actual_type, &actual_format, &nitems, &bytes_after, &data);
            if (trap.SyncAndCheck()) rc = BadWindow;
        }
        bool ok = false;
        if (rc == Success && data && actual_type == XA_WINDOW && actual_format == 32 && nitems > 0) {
            const auto* wins = reinterpret_cast<const Window*>(data);
            // Reverse stacking order so topmost windows come first.
            for (unsigned long i = nitems; i > 0; --i) {
                candidates.push_back(wins[i - 1]);
            }
            ok = true;
        }
        if (data) ::XFree(data);
        return ok;
    };

    if (!read_client_list(net_client_stacking) && !read_client_list(net_client_list)) {
        Window ret_root = None, ret_parent = None;
        Window* children = nullptr;
        unsigned int nchildren = 0;
        Status qok = 0;
        {
            ScopedXErrorTrap trap(dpy);
            qok = ::XQueryTree(dpy, root, &ret_root, &ret_parent, &children, &nchildren);
            if (trap.SyncAndCheck()) qok = 0;
        }
        if (qok && children) {
            for (unsigned int i = nchildren; i > 0; --i) {
                candidates.push_back(children[i - 1]);
            }
            ::XFree(children);
        }
    }

    for (Window w : candidates) {
        if (w == None || w == root) continue;
        XWindowAttributes attr{};
        bool attr_ok = false;
        {
            ScopedXErrorTrap trap(dpy);
            attr_ok = ::XGetWindowAttributes(dpy, w, &attr) != 0;
            if (trap.SyncAndCheck()) attr_ok = false;
        }
        if (!attr_ok || attr.override_redirect || attr.map_state != IsViewable ||
            attr.c_class != InputOutput || attr.width < 2 || attr.height < 2) {
            continue;
        }
        if (ShouldSkipWindowType(dpy, w, net_wm_window_type, type_desktop, type_dock)) {
            continue;
        }
        sources.push_back({
            DesktopSourceKind::Window,
            static_cast<std::intptr_t>(w),
            ReadWindowTitle(dpy, w, net_wm_name, utf8_atom)
        });
    }
    return sources;
}

std::optional<ScreenBinding> ResolveX11ScreenBinding(
    const DesktopSource& source,
    std::uint64_t sourceEpoch,
    std::string shareSessionId) {
    if (!X11CaptureSupported() || sourceEpoch == 0 || shareSessionId.empty()) {
        return std::nullopt;
    }
    DisplayGuard guard;
    if (!guard.dpy) return std::nullopt;
    Display* dpy = guard.dpy;

    if (source.kind == DesktopSourceKind::Screen) {
        const auto screens = QueryX11Screens(dpy);
        std::optional<X11ScreenInfo> matched;
        for (const auto& s : screens) {
            if (s.id == source.id) {
                if (matched) return std::nullopt;
                matched = s;
            }
        }
        if (!matched) return std::nullopt;
        if (matched->width < 320 || matched->height < 180 ||
            matched->width > 16384 || matched->height > 16384) {
            return std::nullopt;
        }
        const double scale = std::min(1.0, 4096.0 / std::max(matched->width, matched->height));
        const std::string key = "x11:screen:" + matched->name + ":" + std::to_string(matched->id);

        ScreenBinding binding;
        binding.share_session_id = std::move(shareSessionId);
        binding.source_epoch = sourceEpoch;
        binding.source_id = matched->id;
        binding.display_name = matched->name;
        binding.device_key = Utf8ToWideBasic(key);
        binding.display_identity_bound = true;
        binding.root_display_name = Utf8ToWideBasic(matched->name);
        binding.physical_x = matched->x;
        binding.physical_y = matched->y;
        binding.physical_width = matched->width;
        binding.physical_height = matched->height;
        binding.canonical_width = std::max(320, static_cast<int>(std::lround(matched->width * scale)));
        binding.canonical_height = std::max(180, static_cast<int>(std::lround(matched->height * scale)));
        return binding;
    }

    if (source.kind == DesktopSourceKind::Window && source.id != 0) {
        int abs_x = 0, abs_y = 0, w = 0, h = 0;
        if (!QueryWindowGeometry(dpy, static_cast<Window>(source.id), abs_x, abs_y, w, h)) {
            return std::nullopt;
        }
        const std::string screen_name = FindEnclosingScreenName(dpy, abs_x, abs_y, w, h);
        const double scale = std::min(1.0, 4096.0 / std::max(w, h));
        const std::string key = "x11:window:" + std::to_string(source.id);

        ScreenBinding binding;
        binding.share_session_id = std::move(shareSessionId);
        binding.source_epoch = sourceEpoch;
        binding.source_id = source.id;
        binding.display_name = screen_name;
        binding.device_key = Utf8ToWideBasic(key);
        binding.display_identity_bound = true;
        binding.root_display_name = Utf8ToWideBasic(screen_name);
        binding.physical_x = abs_x;
        binding.physical_y = abs_y;
        binding.physical_width = w;
        binding.physical_height = h;
        binding.canonical_width = std::max(2, static_cast<int>(std::lround(w * scale)));
        binding.canonical_height = std::max(2, static_cast<int>(std::lround(h * scale)));
        return binding;
    }

    return std::nullopt;
}

ScreenBindingStatus CheckX11ScreenBinding(const ScreenBinding& binding) {
    if (binding.source_epoch == 0 || binding.share_session_id.empty() ||
        binding.device_key.empty()) {
        return RejectBinding("x11_invalid_binding");
    }
    if (!X11CaptureSupported()) {
        return RejectBinding("x11_display_unavailable");
    }
    DisplayGuard guard;
    if (!guard.dpy) {
        return RejectBinding("x11_display_open_failed");
    }
    Display* dpy = guard.dpy;

    if (binding.device_key.rfind(L"x11:screen:", 0) == 0) {
        const auto screens = QueryX11Screens(dpy);
        std::optional<X11ScreenInfo> matched;
        for (const auto& s : screens) {
            if (s.id == binding.source_id) {
                matched = s;
                break;
            }
        }
        if (!matched) {
            return RejectBinding("x11_screen_unavailable");
        }
        if (matched->name != binding.display_name) {
            return RejectBinding("x11_screen_identity_changed");
        }
        if (matched->x != binding.physical_x || matched->y != binding.physical_y ||
            matched->width != binding.physical_width || matched->height != binding.physical_height) {
            g_x11_binding_failures.fetch_add(1, std::memory_order_relaxed);
            g_x11_binding_failure_reason.store("x11_screen_geometry_changed", std::memory_order_relaxed);
            return ScreenBindingStatus::GeometryChanged;
        }
        return ScreenBindingStatus::Valid;
    }

    if (binding.device_key.rfind(L"x11:window:", 0) == 0) {
        if (binding.source_id == 0) {
            return RejectBinding("x11_invalid_window_id");
        }
        int abs_x = 0, abs_y = 0, w = 0, h = 0;
        if (!QueryWindowGeometry(dpy, static_cast<Window>(binding.source_id), abs_x, abs_y, w, h)) {
            return RejectBinding("x11_window_unavailable");
        }
        if (abs_x != binding.physical_x || abs_y != binding.physical_y ||
            w != binding.physical_width || h != binding.physical_height) {
            g_x11_binding_failures.fetch_add(1, std::memory_order_relaxed);
            g_x11_binding_failure_reason.store("x11_window_geometry_changed", std::memory_order_relaxed);
            return ScreenBindingStatus::GeometryChanged;
        }
        return ScreenBindingStatus::Valid;
    }

    return RejectBinding("x11_unknown_binding_kind");
}

DesktopCaptureObservation ObserveX11Capture() {
    DesktopCaptureObservation obs;
    obs.frames = g_x11_frames.load(std::memory_order_relaxed);
    if (obs.frames > 0) {
        obs.backend = g_x11_backend.load(std::memory_order_relaxed);
    }
    obs.failures = g_x11_failures.load(std::memory_order_relaxed);
    obs.failure_reason = g_x11_failure_reason.load(std::memory_order_relaxed);
    obs.binding_failures = g_x11_binding_failures.load(std::memory_order_relaxed);
    obs.binding_failure_reason = g_x11_binding_failure_reason.load(std::memory_order_relaxed);
    obs.delivered_cpu_frames = obs.frames;
    return obs;
}

} // namespace livekit::linux_capture
