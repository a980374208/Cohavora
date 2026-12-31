// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/global_ptt_monitor.h"
#include "src/platform/linux/x11_qt_display_trap_linux.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QSocketNotifier>
#include <QtCore/QTimer>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusVariant>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>

#include <array>
#include <cstring>
#include <memory>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace {

struct PortalShortcutSpec {
    QString id;
    QVariantMap properties;
};
using PortalShortcutSpecList = QList<PortalShortcutSpec>;

QDBusArgument &operator<<(QDBusArgument &arg, const PortalShortcutSpec &spec) {
    arg.beginStructure();
    arg << spec.id << spec.properties;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, PortalShortcutSpec &spec) {
    arg.beginStructure();
    arg >> spec.id >> spec.properties;
    arg.endStructure();
    return arg;
}

} // namespace

Q_DECLARE_METATYPE(PortalShortcutSpec)
Q_DECLARE_METATYPE(PortalShortcutSpecList)

namespace MeetingUI::Platform {
namespace {

constexpr int kHoldWatchdogIntervalMs = 50;
constexpr int kKeymapPollFallbackMs = 25;

enum class LinuxSessionBackend {
    X11,
    Wayland,
    HeadlessOrOther,
};

LinuxSessionBackend DetectSessionBackend() {
    if (!QCoreApplication::instance()) {
        return LinuxSessionBackend::HeadlessOrOther;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    if (platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"))) {
        return LinuxSessionBackend::X11;
    }
    if (platform.contains(QStringLiteral("wayland"))) {
        return LinuxSessionBackend::Wayland;
    }
    return LinuxSessionBackend::HeadlessOrOther;
}

#if defined(__linux__)
constexpr int kX11GenericEvent = 35;
constexpr int kXIAllMasterDevices = 1;
constexpr int kXI_RawKeyPress = 13;
constexpr int kXI_RawKeyRelease = 14;
constexpr int kXI_RawButtonPress = 15;
constexpr int kXI_RawButtonRelease = 16;
constexpr int kXIKeyRepeatFlag = (1 << 16);

struct X11GenericEventCookie {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    int extension;
    int evtype;
    unsigned int cookie;
    void *data;
};

union X11RawUnionEvent {
    int type;
    X11GenericEventCookie xcookie;
    long pad[24];
};

struct XI2EventMask {
    int deviceid;
    int mask_len;
    unsigned char *mask;
};

struct XI2ValuatorState {
    int mask_len;
    unsigned char *mask;
    double *values;
};

struct XI2RawEvent {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    int extension;
    int evtype;
    unsigned long time;
    int deviceid;
    int sourceid;
    int detail;
    int flags;
    XI2ValuatorState valuators;
    double *raw_values;
};

struct X11InputDynamicApi final {
    using XOpenDisplayFn = void *(*)(const char *);
    using XCloseDisplayFn = int (*)(void *);
    using XDefaultRootWindowFn = unsigned long (*)(void *);
    using XConnectionNumberFn = int (*)(void *);
    using XPendingFn = int (*)(void *);
    using XNextEventFn = int (*)(void *, X11RawUnionEvent *);
    using XFlushFn = int (*)(void *);
    using XSyncFn = int (*)(void *, int);
    using XQueryExtensionFn = int (*)(void *, const char *, int *, int *, int *);
    using XGetEventDataFn = int (*)(void *, X11GenericEventCookie *);
    using XFreeEventDataFn = void (*)(void *, X11GenericEventCookie *);
    using XKeysymToKeycodeFn = unsigned char (*)(void *, unsigned long);
    using XQueryKeymapFn = int (*)(void *, char[32]);
    using XIQueryVersionFn = int (*)(void *, int *, int *);
    using XISelectEventsFn = int (*)(void *, unsigned long, XI2EventMask *, int);

    void *x11 = nullptr;
    void *xi = nullptr;
    XOpenDisplayFn openDisplay = nullptr;
    XCloseDisplayFn closeDisplay = nullptr;
    XDefaultRootWindowFn defaultRootWindow = nullptr;
    XConnectionNumberFn connectionNumber = nullptr;
    XPendingFn pending = nullptr;
    XNextEventFn nextEvent = nullptr;
    XFlushFn flush = nullptr;
    XSyncFn sync = nullptr;
    detail::XSetErrorHandlerFn setErrorHandler = nullptr;
    XQueryExtensionFn queryExtension = nullptr;
    XGetEventDataFn getEventData = nullptr;
    XFreeEventDataFn freeEventData = nullptr;
    XKeysymToKeycodeFn keysymToKeycode = nullptr;
    XQueryKeymapFn queryKeymap = nullptr;
    XIQueryVersionFn xiQueryVersion = nullptr;
    XISelectEventsFn xiSelectEvents = nullptr;

    X11InputDynamicApi() {
        x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (x11) {
            openDisplay = reinterpret_cast<XOpenDisplayFn>(dlsym(x11, "XOpenDisplay"));
            closeDisplay = reinterpret_cast<XCloseDisplayFn>(dlsym(x11, "XCloseDisplay"));
            defaultRootWindow = reinterpret_cast<XDefaultRootWindowFn>(
                dlsym(x11, "XDefaultRootWindow"));
            connectionNumber = reinterpret_cast<XConnectionNumberFn>(
                dlsym(x11, "XConnectionNumber"));
            pending = reinterpret_cast<XPendingFn>(dlsym(x11, "XPending"));
            nextEvent = reinterpret_cast<XNextEventFn>(dlsym(x11, "XNextEvent"));
            flush = reinterpret_cast<XFlushFn>(dlsym(x11, "XFlush"));
            sync = reinterpret_cast<XSyncFn>(dlsym(x11, "XSync"));
            setErrorHandler = reinterpret_cast<detail::XSetErrorHandlerFn>(
                dlsym(x11, "XSetErrorHandler"));
            queryExtension = reinterpret_cast<XQueryExtensionFn>(
                dlsym(x11, "XQueryExtension"));
            getEventData = reinterpret_cast<XGetEventDataFn>(dlsym(x11, "XGetEventData"));
            freeEventData = reinterpret_cast<XFreeEventDataFn>(dlsym(x11, "XFreeEventData"));
            keysymToKeycode = reinterpret_cast<XKeysymToKeycodeFn>(
                dlsym(x11, "XKeysymToKeycode"));
            queryKeymap = reinterpret_cast<XQueryKeymapFn>(dlsym(x11, "XQueryKeymap"));
        }
        xi = dlopen("libXi.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (xi) {
            xiQueryVersion = reinterpret_cast<XIQueryVersionFn>(dlsym(xi, "XIQueryVersion"));
            xiSelectEvents = reinterpret_cast<XISelectEventsFn>(dlsym(xi, "XISelectEvents"));
        }
    }

    bool baseX11Ready() const noexcept {
        return openDisplay && closeDisplay && defaultRootWindow && flush && sync &&
               setErrorHandler && keysymToKeycode && queryKeymap;
    }

    bool xi2Ready() const noexcept {
        return baseX11Ready() && connectionNumber && pending && nextEvent &&
               queryExtension && getEventData && freeEventData &&
               xiQueryVersion && xiSelectEvents;
    }
};

const X11InputDynamicApi &GetX11InputApi() {
    static const X11InputDynamicApi api;
    return api;
}

int QtKeyToX11Keysyms(int qtKey, std::array<unsigned long, 4> &outSyms) {
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        outSyms[0] = static_cast<unsigned long>('a' + (qtKey - Qt::Key_A));
        return 1;
    }
    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
        outSyms[0] = static_cast<unsigned long>('0' + (qtKey - Qt::Key_0));
        return 1;
    }
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24) {
        outSyms[0] = static_cast<unsigned long>(0xFFBE + (qtKey - Qt::Key_F1)); // XK_F1..XK_F24
        return 1;
    }

    switch (qtKey) {
    case Qt::Key_Space:
        outSyms[0] = 0x0020; // XK_space
        return 1;
    case Qt::Key_Control:
        outSyms[0] = 0xFFE3; // XK_Control_L
        outSyms[1] = 0xFFE4; // XK_Control_R
        return 2;
    case Qt::Key_Shift:
        outSyms[0] = 0xFFE1; // XK_Shift_L
        outSyms[1] = 0xFFE2; // XK_Shift_R
        return 2;
    case Qt::Key_Alt:
        outSyms[0] = 0xFFE9; // XK_Alt_L
        outSyms[1] = 0xFFEA; // XK_Alt_R
        return 2;
    case Qt::Key_AltGr:
        outSyms[0] = 0xFE03; // XK_ISO_Level3_Shift
        return 1;
    case Qt::Key_Meta:
    case Qt::Key_Super_L:
    case Qt::Key_Super_R:
        outSyms[0] = 0xFFEB; // XK_Super_L
        outSyms[1] = 0xFFEC; // XK_Super_R
        outSyms[2] = 0xFFE7; // XK_Meta_L
        outSyms[3] = 0xFFE8; // XK_Meta_R
        return 4;
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde:
        outSyms[0] = 0x0060; // XK_grave
        return 1;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        outSyms[0] = 0xFF09; // XK_Tab
        return 1;
    case Qt::Key_CapsLock:
        outSyms[0] = 0xFFE5; // XK_Caps_Lock
        return 1;
    case Qt::Key_Escape:
        outSyms[0] = 0xFF1B; // XK_Escape
        return 1;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        outSyms[0] = 0xFF0D; // XK_Return
        return 1;
    case Qt::Key_Backspace:
        outSyms[0] = 0xFF08; // XK_BackSpace
        return 1;
    case Qt::Key_Insert:
        outSyms[0] = 0xFF63; // XK_Insert
        return 1;
    case Qt::Key_Delete:
        outSyms[0] = 0xFFFF; // XK_Delete
        return 1;
    case Qt::Key_Home:
        outSyms[0] = 0xFF50; // XK_Home
        return 1;
    case Qt::Key_Left:
        outSyms[0] = 0xFF51; // XK_Left
        return 1;
    case Qt::Key_Up:
        outSyms[0] = 0xFF52; // XK_Up
        return 1;
    case Qt::Key_Right:
        outSyms[0] = 0xFF53; // XK_Right
        return 1;
    case Qt::Key_Down:
        outSyms[0] = 0xFF54; // XK_Down
        return 1;
    case Qt::Key_PageUp:
        outSyms[0] = 0xFF55; // XK_Page_Up
        return 1;
    case Qt::Key_PageDown:
        outSyms[0] = 0xFF56; // XK_Page_Down
        return 1;
    case Qt::Key_End:
        outSyms[0] = 0xFF57; // XK_End
        return 1;
    case Qt::Key_Minus:
        outSyms[0] = 0x002D;
        return 1;
    case Qt::Key_Equal:
        outSyms[0] = 0x003D;
        return 1;
    case Qt::Key_BracketLeft:
        outSyms[0] = 0x005B;
        return 1;
    case Qt::Key_BracketRight:
        outSyms[0] = 0x005D;
        return 1;
    case Qt::Key_Backslash:
        outSyms[0] = 0x005C;
        return 1;
    case Qt::Key_Semicolon:
        outSyms[0] = 0x003B;
        return 1;
    case Qt::Key_Apostrophe:
        outSyms[0] = 0x0027;
        return 1;
    case Qt::Key_Comma:
        outSyms[0] = 0x002C;
        return 1;
    case Qt::Key_Period:
        outSyms[0] = 0x002E;
        return 1;
    case Qt::Key_Slash:
        outSyms[0] = 0x002F;
        return 1;
    default:
        return 0;
    }
}

int QtMouseButtonToX11Button(int mouseButton) {
    switch (mouseButton) {
    case Qt::MiddleButton:
        return 2;
    case Qt::BackButton:
        return 8;
    case Qt::ForwardButton:
        return 9;
    default:
        return 0;
    }
}
#endif

bool ProbeWaylandPortalGlobalShortcuts() {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return false;
    }
    const QString portalService = QStringLiteral("org.freedesktop.portal.Desktop");
    QDBusMessage hasOwnerMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("NameHasOwner"));
    hasOwnerMsg << portalService;
    const QDBusMessage hasOwnerReply = bus.call(hasOwnerMsg, QDBus::Block, 400);
    if (hasOwnerReply.type() != QDBusMessage::ReplyMessage ||
        hasOwnerReply.arguments().isEmpty() ||
        !hasOwnerReply.arguments().front().toBool()) {
        return false;
    }

    QDBusMessage propMsg = QDBusMessage::createMethodCall(
        portalService,
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    propMsg << QStringLiteral("org.freedesktop.portal.GlobalShortcuts")
            << QStringLiteral("version");
    const QDBusMessage propReply = bus.call(propMsg, QDBus::Block, 400);
    if (propReply.type() != QDBusMessage::ReplyMessage ||
        propReply.arguments().isEmpty()) {
        return false;
    }
    QVariant rawVal = propReply.arguments().front();
    if (rawVal.canConvert<QDBusVariant>()) {
        rawVal = rawVal.value<QDBusVariant>().variant();
    }
    return rawVal.toUInt() >= 1;
}

QString FormatLinuxBindingDisplay(const GlobalPttBinding &binding) {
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
        return QStringLiteral("Super");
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

QString BuildPortalPreferredTrigger(const GlobalPttBinding &binding) {
    if (binding.mouseButton != 0) {
        return {};
    }
    if (binding.qtKey >= Qt::Key_A && binding.qtKey <= Qt::Key_Z) {
        return QString(QChar::fromLatin1(static_cast<char>('a' + (binding.qtKey - Qt::Key_A))));
    }
    if (binding.qtKey >= Qt::Key_0 && binding.qtKey <= Qt::Key_9) {
        return QString(QChar::fromLatin1(static_cast<char>('0' + (binding.qtKey - Qt::Key_0))));
    }
    if (binding.qtKey >= Qt::Key_F1 && binding.qtKey <= Qt::Key_F24) {
        return QStringLiteral("F%1").arg(1 + (binding.qtKey - Qt::Key_F1));
    }
    switch (binding.qtKey) {
    case Qt::Key_Space:
        return QStringLiteral("space");
    case Qt::Key_QuoteLeft:
        return QStringLiteral("grave");
    case Qt::Key_Tab:
        return QStringLiteral("Tab");
    case Qt::Key_CapsLock:
        return QStringLiteral("Caps_Lock");
    default:
        return {};
    }
}

QString SanitizeBusSenderToken(const QString &baseService) {
    QString token = baseService;
    if (token.startsWith(QLatin1Char(':'))) {
        token.remove(0, 1);
    }
    token.replace(QLatin1Char('.'), QLatin1Char('_'));
    return token;
}

bool SameBinding(const GlobalPttBinding &a, const GlobalPttBinding &b) {
    return a.qtKey == b.qtKey &&
           a.nativeScanOrVk == b.nativeScanOrVk &&
           a.mouseButton == b.mouseButton;
}

} // namespace

class GlobalPttMonitorLinux final : public GlobalPttMonitor {
    Q_OBJECT
public:
    explicit GlobalPttMonitorLinux(QObject *parent = nullptr)
        : GlobalPttMonitor(parent)
        , sessionBackend_(DetectSessionBackend()) {
        qDBusRegisterMetaType<PortalShortcutSpec>();
        qDBusRegisterMetaType<PortalShortcutSpecList>();

        if (sessionBackend_ == LinuxSessionBackend::X11) {
            capability_ = isX11BindingSupported(binding_)
                ? GlobalPttCapability::GlobalNative
                : GlobalPttCapability::WindowFocusedOnly;
        } else if (sessionBackend_ == LinuxSessionBackend::Wayland) {
            portalAvailable_ = ProbeWaylandPortalGlobalShortcuts();
            // Stay in WindowFocusedOnly until BindShortcuts confirms response == 0
            // so focused-window fallback remains usable before portal authorization completes.
            capability_ = GlobalPttCapability::WindowFocusedOnly;
        } else {
            capability_ = GlobalPttCapability::WindowFocusedOnly;
        }

        watchdogTimer_.setInterval(kHoldWatchdogIntervalMs);
        connect(&watchdogTimer_, &QTimer::timeout, this, [this] {
            if (!pressed_) {
                watchdogTimer_.stop();
                return;
            }
#if defined(__linux__)
            if (sessionBackend_ == LinuxSessionBackend::X11 &&
                x11Display_ &&
                binding_.mouseButton == 0 &&
                !isX11TargetKeyPhysicallyDown()) {
                setPressedState(false);
            }
#endif
        });

        keymapPollTimer_.setInterval(kKeymapPollFallbackMs);
        connect(&keymapPollTimer_, &QTimer::timeout, this, [this] {
#if defined(__linux__)
            if (!enabled_ || !x11Display_ || binding_.mouseButton != 0) {
                return;
            }
            setPressedState(isX11TargetKeyPhysicallyDown());
#endif
        });
    }

    ~GlobalPttMonitorLinux() override {
        watchdogTimer_.stop();
        keymapPollTimer_.stop();
        teardownX11();
        teardownWaylandPortal();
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
        if (!enabled_) {
            if (sessionBackend_ == LinuxSessionBackend::X11) {
                updateCapability(isX11BindingSupported(binding_)
                                     ? GlobalPttCapability::GlobalNative
                                     : GlobalPttCapability::WindowFocusedOnly);
            } else if (sessionBackend_ == LinuxSessionBackend::Wayland) {
                updateCapability(GlobalPttCapability::WindowFocusedOnly);
            }
            return;
        }
        if (sessionBackend_ == LinuxSessionBackend::X11) {
            teardownX11();
            if (setupX11()) {
                updateCapability(GlobalPttCapability::GlobalNative);
            } else {
                updateCapability(GlobalPttCapability::WindowFocusedOnly);
            }
        } else if (sessionBackend_ == LinuxSessionBackend::Wayland) {
            // Recreate Portal session on rebind so the desktop portal binds the new trigger cleanly,
            // keeping WindowFocusedOnly active until onPortalBindShortcutsResponse(0).
            teardownWaylandPortal();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
            if (portalAvailable_ && binding_.mouseButton == 0) {
                if (!setupWaylandPortal()) {
                    teardownWaylandPortal();
                }
            }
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
            keymapPollTimer_.stop();
            teardownX11();
            teardownWaylandPortal();
            if (sessionBackend_ == LinuxSessionBackend::Wayland) {
                updateCapability(GlobalPttCapability::WindowFocusedOnly);
            }
            return;
        }

        if (sessionBackend_ == LinuxSessionBackend::X11) {
            if (setupX11()) {
                updateCapability(GlobalPttCapability::GlobalNative);
            } else {
                teardownX11();
                updateCapability(GlobalPttCapability::WindowFocusedOnly);
            }
        } else if (sessionBackend_ == LinuxSessionBackend::Wayland) {
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
            if (portalAvailable_ && binding_.mouseButton == 0) {
                if (!setupWaylandPortal()) {
                    teardownWaylandPortal();
                }
            } else {
                teardownWaylandPortal();
            }
        } else {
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
        return FormatLinuxBindingDisplay(binding_);
    }

    void notifyFocusedKeyTransition(int qtKey, bool pressed) override {
        if (!enabled_ || capability_ != GlobalPttCapability::WindowFocusedOnly) {
            return;
        }
        if (binding_.mouseButton == 0 && qtKey != 0 && qtKey == binding_.qtKey) {
            setPressedState(pressed);
        }
    }

private slots:
    void onPortalCreateSessionResponse(uint response, const QVariantMap &results) {
        const bool wasExpecting = !createRequestPath_.isEmpty();
        disconnectPortalRequest(createRequestPath_, SLOT(onPortalCreateSessionResponse(uint,QVariantMap)));
        createRequestPath_.clear();
        QString sessionHandle = results.value(QStringLiteral("session_handle")).toString();
        if (sessionHandle.isEmpty()) {
            const auto objPath = qdbus_cast<QDBusObjectPath>(
                results.value(QStringLiteral("session_handle")));
            sessionHandle = objPath.path();
        }
        if (!wasExpecting || !enabled_ || binding_.mouseButton != 0) {
            if (response == 0 && !sessionHandle.isEmpty()) {
                auto bus = QDBusConnection::sessionBus();
                if (bus.isConnected()) {
                    QDBusMessage closeMsg = QDBusMessage::createMethodCall(
                        QStringLiteral("org.freedesktop.portal.Desktop"),
                        sessionHandle,
                        QStringLiteral("org.freedesktop.portal.Session"),
                        QStringLiteral("Close"));
                    bus.asyncCall(closeMsg);
                }
            }
            return;
        }
        if (response != 0 || sessionHandle.isEmpty()) {
            teardownWaylandPortal();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
            return;
        }
        portalSessionPath_ = sessionHandle;
        bindPortalShortcut();
    }

    void onPortalBindShortcutsResponse(uint response, const QVariantMap &) {
        const bool wasExpecting = !bindRequestPath_.isEmpty();
        disconnectPortalRequest(bindRequestPath_, SLOT(onPortalBindShortcutsResponse(uint,QVariantMap)));
        bindRequestPath_.clear();
        if (!wasExpecting || !enabled_ || binding_.mouseButton != 0) {
            return;
        }
        if (response != 0) {
            teardownWaylandPortal();
            updateCapability(GlobalPttCapability::WindowFocusedOnly);
            return;
        }
        updateCapability(GlobalPttCapability::GlobalNative);
    }

    void onPortalActivated(
        const QDBusObjectPath &sessionHandle,
        const QString &shortcutId,
        qulonglong,
        const QVariantMap &) {
        if (!enabled_ || capability_ != GlobalPttCapability::GlobalNative) {
            return;
        }
        if (!portalSessionPath_.isEmpty() && sessionHandle.path() != portalSessionPath_) {
            return;
        }
        if (shortcutId == QLatin1String("cohavora_ptt")) {
            setPressedState(true);
        }
    }

    void onPortalDeactivated(
        const QDBusObjectPath &sessionHandle,
        const QString &shortcutId,
        qulonglong,
        const QVariantMap &) {
        if (!enabled_) {
            return;
        }
        if (!portalSessionPath_.isEmpty() && sessionHandle.path() != portalSessionPath_) {
            return;
        }
        if (shortcutId == QLatin1String("cohavora_ptt")) {
            setPressedState(false);
        }
    }

private:
    bool isX11BindingSupported(const GlobalPttBinding &binding) const {
#if !defined(__linux__)
        (void)binding;
        return false;
#else
        const auto &api = GetX11InputApi();
        if (!api.baseX11Ready()) {
            return false;
        }
        if (binding.mouseButton != 0) {
            return api.xi2Ready() && QtMouseButtonToX11Button(binding.mouseButton) != 0;
        }
        if (binding.nativeScanOrVk != 0 && binding.nativeScanOrVk <= 255) {
            return true;
        }
        std::array<unsigned long, 4> syms{};
        return QtKeyToX11Keysyms(binding.qtKey, syms) > 0;
#endif
    }

    bool setupX11() {
#if !defined(__linux__)
        return false;
#else
        const auto &api = GetX11InputApi();
        if (!api.baseX11Ready()) {
            return false;
        }
        x11Display_ = api.openDisplay(nullptr);
        if (!x11Display_) {
            return false;
        }

        detail::ProcessX11ErrorTrapGuard trap(api.setErrorHandler, x11Display_);
        resolveX11Targets();
        if (binding_.mouseButton == 0 && targetKeycodeCount_ == 0) {
            (void)trap.release();
            teardownX11();
            return false;
        }
        if (binding_.mouseButton != 0 && targetX11Button_ == 0) {
            (void)trap.release();
            teardownX11();
            return false;
        }

        bool xiSelected = false;
        if (api.xi2Ready()) {
            int evBase = 0;
            int errBase = 0;
            if (api.queryExtension(x11Display_, "XInputExtension", &xiOpcode_, &evBase, &errBase)) {
                int major = 2;
                int minor = 0;
                if (api.xiQueryVersion(x11Display_, &major, &minor) == 0 && major >= 2) {
                    unsigned char maskBytes[4]{};
                    const auto setMaskBit = [&maskBytes](int ev) {
                        maskBytes[ev >> 3] |= static_cast<unsigned char>(1u << (ev & 7));
                    };
                    if (binding_.mouseButton == 0) {
                        setMaskBit(kXI_RawKeyPress);
                        setMaskBit(kXI_RawKeyRelease);
                    } else {
                        setMaskBit(kXI_RawButtonPress);
                        setMaskBit(kXI_RawButtonRelease);
                    }
                    XI2EventMask mask{};
                    mask.deviceid = kXIAllMasterDevices;
                    mask.mask_len = sizeof(maskBytes);
                    mask.mask = maskBytes;
                    const unsigned long root = api.defaultRootWindow(x11Display_);
                    if (root != 0 && api.xiSelectEvents(x11Display_, root, &mask, 1) == 0) {
                        api.sync(x11Display_, 0);
                        xiSelected = !trap.hasError();
                    }
                }
            }
        }
        (void)trap.release();

        if (xiSelected) {
            const int fd = api.connectionNumber(x11Display_);
            if (fd >= 0) {
                x11Notifier_ = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read, this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                connect(x11Notifier_.get(), &QSocketNotifier::activated, this, [this] {
                    drainX11Events();
                });
#else
                connect(
                    x11Notifier_.get(),
                    static_cast<void (QSocketNotifier::*)(int)>(&QSocketNotifier::activated),
                    this,
                    [this](int) { drainX11Events(); });
#endif
                return true;
            }
        }

        // Fallback to XQueryKeymap polling on X11 when libXi.so.6 is absent and binding is a keyboard key.
        if (binding_.mouseButton == 0) {
            keymapPollTimer_.start();
            return true;
        }

        teardownX11();
        return false;
#endif
    }

    void teardownX11() {
#if defined(__linux__)
        keymapPollTimer_.stop();
        if (x11Notifier_) {
            x11Notifier_->setEnabled(false);
            x11Notifier_.reset();
        }
        if (x11Display_) {
            const auto &api = GetX11InputApi();
            if (api.closeDisplay) {
                api.closeDisplay(x11Display_);
            }
            x11Display_ = nullptr;
        }
        xiOpcode_ = -1;
        targetKeycodeCount_ = 0;
        targetX11Button_ = 0;
#endif
    }

#if defined(__linux__)
    void resolveX11Targets() {
        targetKeycodes_.fill(0);
        targetKeycodeCount_ = 0;
        targetX11Button_ = 0;

        if (binding_.mouseButton != 0) {
            targetX11Button_ = QtMouseButtonToX11Button(binding_.mouseButton);
            return;
        }
        if (binding_.nativeScanOrVk != 0 && binding_.nativeScanOrVk <= 255) {
            targetKeycodes_[0] = static_cast<unsigned char>(binding_.nativeScanOrVk);
            targetKeycodeCount_ = 1;
            return;
        }
        const auto &api = GetX11InputApi();
        if (!x11Display_ || !api.keysymToKeycode) {
            return;
        }
        std::array<unsigned long, 4> syms{};
        const int symCount = QtKeyToX11Keysyms(binding_.qtKey, syms);
        for (int i = 0; i < symCount && targetKeycodeCount_ < static_cast<int>(targetKeycodes_.size()); ++i) {
            const unsigned char code = api.keysymToKeycode(x11Display_, syms[i]);
            if (code != 0) {
                targetKeycodes_[static_cast<std::size_t>(targetKeycodeCount_++)] = code;
            }
        }
    }

    bool matchesX11Keycode(int detail) const {
        if (detail <= 0 || detail > 255) {
            return false;
        }
        const auto code = static_cast<unsigned char>(detail);
        for (int i = 0; i < targetKeycodeCount_; ++i) {
            if (targetKeycodes_[static_cast<std::size_t>(i)] == code) {
                return true;
            }
        }
        return false;
    }

    bool isX11TargetKeyPhysicallyDown() const {
        const auto &api = GetX11InputApi();
        if (!x11Display_ || !api.queryKeymap || targetKeycodeCount_ == 0) {
            return false;
        }
        char keymap[32]{};
        api.queryKeymap(x11Display_, keymap);
        for (int i = 0; i < targetKeycodeCount_; ++i) {
            const unsigned char code = targetKeycodes_[static_cast<std::size_t>(i)];
            if ((static_cast<unsigned char>(keymap[code >> 3]) & (1u << (code & 7))) != 0) {
                return true;
            }
        }
        return false;
    }

    void drainX11Events() {
        const auto &api = GetX11InputApi();
        if (!x11Display_ || !api.pending || !api.nextEvent) {
            return;
        }
        detail::ProcessX11ErrorTrapGuard trap(api.setErrorHandler, x11Display_);
        while (api.pending(x11Display_) > 0) {
            X11RawUnionEvent ev{};
            api.nextEvent(x11Display_, &ev);
            if (!enabled_ || ev.type != kX11GenericEvent || ev.xcookie.extension != xiOpcode_) {
                continue;
            }
            if (!api.getEventData(x11Display_, &ev.xcookie)) {
                continue;
            }
            const auto *raw = static_cast<const XI2RawEvent *>(ev.xcookie.data);
            if (raw) {
                switch (ev.xcookie.evtype) {
                case kXI_RawKeyPress:
                    if (binding_.mouseButton == 0 &&
                        (raw->flags & kXIKeyRepeatFlag) == 0 &&
                        matchesX11Keycode(raw->detail)) {
                        setPressedState(true);
                    }
                    break;
                case kXI_RawKeyRelease:
                    if (binding_.mouseButton == 0 &&
                        matchesX11Keycode(raw->detail) &&
                        !isX11TargetKeyPhysicallyDown()) {
                        setPressedState(false);
                    }
                    break;
                case kXI_RawButtonPress:
                    if (binding_.mouseButton != 0 && raw->detail == targetX11Button_) {
                        setPressedState(true);
                    }
                    break;
                case kXI_RawButtonRelease:
                    if (binding_.mouseButton != 0 && raw->detail == targetX11Button_) {
                        setPressedState(false);
                    }
                    break;
                default:
                    break;
                }
            }
            api.freeEventData(x11Display_, &ev.xcookie);
        }
        (void)trap.release();
    }
#endif

    bool setupWaylandPortal() {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected()) {
            return false;
        }
        const QString portalService = QStringLiteral("org.freedesktop.portal.Desktop");
        const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
        const QString shortcutsIface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");

        if (!portalSignalsConnected_) {
            const bool okAct = bus.connect(
                portalService,
                portalPath,
                shortcutsIface,
                QStringLiteral("Activated"),
                this,
                SLOT(onPortalActivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
            const bool okDeact = bus.connect(
                portalService,
                portalPath,
                shortcutsIface,
                QStringLiteral("Deactivated"),
                this,
                SLOT(onPortalDeactivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
            portalSignalsConnected_ = okAct && okDeact;
            if (!portalSignalsConnected_) {
                return false;
            }
        }

        if (!createRequestPath_.isEmpty()) {
            return true;
        }

        const QString senderToken = SanitizeBusSenderToken(bus.baseService());
        if (senderToken.isEmpty()) {
            return false;
        }
        const QString reqToken = QStringLiteral("cohavora_ptt_req_%1").arg(++portalTokenSeq_);
        const QString sessToken = QStringLiteral("cohavora_ptt_sess_%1").arg(portalTokenSeq_);
        createRequestPath_ = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
                                 .arg(senderToken, reqToken);

        bus.connect(
            portalService,
            createRequestPath_,
            QStringLiteral("org.freedesktop.portal.Request"),
            QStringLiteral("Response"),
            this,
            SLOT(onPortalCreateSessionResponse(uint,QVariantMap)));

        QVariantMap options;
        options.insert(QStringLiteral("handle_token"), reqToken);
        options.insert(QStringLiteral("session_handle_token"), sessToken);

        QDBusMessage msg = QDBusMessage::createMethodCall(
            portalService,
            portalPath,
            shortcutsIface,
            QStringLiteral("CreateSession"));
        msg << options;
        bus.asyncCall(msg);
        return true;
    }

    void bindPortalShortcut() {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || portalSessionPath_.isEmpty()) {
            return;
        }
        disconnectPortalRequest(bindRequestPath_, SLOT(onPortalBindShortcutsResponse(uint,QVariantMap)));
        bindRequestPath_.clear();
        const QString senderToken = SanitizeBusSenderToken(bus.baseService());
        const QString reqToken = QStringLiteral("cohavora_ptt_bind_%1").arg(++portalTokenSeq_);
        bindRequestPath_ = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
                               .arg(senderToken, reqToken);

        bus.connect(
            QStringLiteral("org.freedesktop.portal.Desktop"),
            bindRequestPath_,
            QStringLiteral("org.freedesktop.portal.Request"),
            QStringLiteral("Response"),
            this,
            SLOT(onPortalBindShortcutsResponse(uint,QVariantMap)));

        PortalShortcutSpec spec;
        spec.id = QStringLiteral("cohavora_ptt");
        spec.properties.insert(
            QStringLiteral("description"),
            QCoreApplication::translate("MeetingUI", "Push to Talk"));
        const QString trigger = BuildPortalPreferredTrigger(binding_);
        if (!trigger.isEmpty()) {
            spec.properties.insert(QStringLiteral("preferred_trigger"), trigger);
        }
        PortalShortcutSpecList shortcuts;
        shortcuts.push_back(spec);

        QVariantMap options;
        options.insert(QStringLiteral("handle_token"), reqToken);

        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.portal.Desktop"),
            QStringLiteral("/org/freedesktop/portal/desktop"),
            QStringLiteral("org.freedesktop.portal.GlobalShortcuts"),
            QStringLiteral("BindShortcuts"));
        msg << QVariant::fromValue(QDBusObjectPath(portalSessionPath_))
            << QVariant::fromValue(shortcuts)
            << QString()
            << options;
        bus.asyncCall(msg);
    }

    void disconnectPortalRequest(const QString &requestPath, const char *slotName) {
        if (requestPath.isEmpty()) {
            return;
        }
        auto bus = QDBusConnection::sessionBus();
        if (bus.isConnected()) {
            bus.disconnect(
                QStringLiteral("org.freedesktop.portal.Desktop"),
                requestPath,
                QStringLiteral("org.freedesktop.portal.Request"),
                QStringLiteral("Response"),
                this,
                slotName);
        }
    }

    void teardownWaylandPortal() {
        disconnectPortalRequest(createRequestPath_, SLOT(onPortalCreateSessionResponse(uint,QVariantMap)));
        createRequestPath_.clear();
        disconnectPortalRequest(bindRequestPath_, SLOT(onPortalBindShortcutsResponse(uint,QVariantMap)));
        bindRequestPath_.clear();

        auto bus = QDBusConnection::sessionBus();
        if (portalSignalsConnected_ && bus.isConnected()) {
            bus.disconnect(
                QStringLiteral("org.freedesktop.portal.Desktop"),
                QStringLiteral("/org/freedesktop/portal/desktop"),
                QStringLiteral("org.freedesktop.portal.GlobalShortcuts"),
                QStringLiteral("Activated"),
                this,
                SLOT(onPortalActivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
            bus.disconnect(
                QStringLiteral("org.freedesktop.portal.Desktop"),
                QStringLiteral("/org/freedesktop/portal/desktop"),
                QStringLiteral("org.freedesktop.portal.GlobalShortcuts"),
                QStringLiteral("Deactivated"),
                this,
                SLOT(onPortalDeactivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
            portalSignalsConnected_ = false;
        }
        if (!portalSessionPath_.isEmpty() && bus.isConnected()) {
            QDBusMessage closeMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.freedesktop.portal.Desktop"),
                portalSessionPath_,
                QStringLiteral("org.freedesktop.portal.Session"),
                QStringLiteral("Close"));
            bus.asyncCall(closeMsg);
            portalSessionPath_.clear();
        }
    }

    void setPressedState(bool nextPressed) {
        if (pressed_ == nextPressed) {
            return;
        }
        pressed_ = nextPressed;
        if (pressed_) {
            if (sessionBackend_ == LinuxSessionBackend::X11 &&
                capability_ == GlobalPttCapability::GlobalNative &&
                binding_.mouseButton == 0 &&
                !keymapPollTimer_.isActive()) {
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

    LinuxSessionBackend sessionBackend_ = LinuxSessionBackend::HeadlessOrOther;
    GlobalPttBinding binding_{};
    GlobalPttCapability capability_ = GlobalPttCapability::WindowFocusedOnly;
    QTimer watchdogTimer_;
    QTimer keymapPollTimer_;
#if defined(__linux__)
    void *x11Display_ = nullptr;
    std::unique_ptr<QSocketNotifier> x11Notifier_;
    int xiOpcode_ = -1;
    std::array<unsigned char, 4> targetKeycodes_{};
    int targetKeycodeCount_ = 0;
    int targetX11Button_ = 0;
#endif
    QString createRequestPath_;
    QString bindRequestPath_;
    QString portalSessionPath_;
    uint32_t portalTokenSeq_ = 0;
    bool portalAvailable_ = false;
    bool portalSignalsConnected_ = false;
    bool enabled_ = false;
    bool pressed_ = false;
};

std::unique_ptr<GlobalPttMonitor> GlobalPttMonitor::create(QObject *parent) {
    return std::make_unique<GlobalPttMonitorLinux>(parent);
}

} // namespace MeetingUI::Platform

#include "global_ptt_monitor_linux.moc"
