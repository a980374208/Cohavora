// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "linux_xcb_window_shadow.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>
#include <QtCore/QtMath>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>
#include <qpa/qplatformnativeinterface.h>

#include <xcb/shape.h>
#include <xcb/xcb.h>

#include <cstdlib>
#include <memory>

namespace MeetingUI {
namespace {

template <typename T>
using Reply = std::unique_ptr<T, decltype(&std::free)>;

template <typename T>
Reply<T> ownReply(T *reply) {
    return Reply<T>(reply, &std::free);
}

bool requestSucceeded(xcb_connection_t *connection, xcb_void_cookie_t cookie) {
    return !ownReply(xcb_request_check(connection, cookie));
}

void assertUiThread() {
    Q_ASSERT(!QCoreApplication::instance() ||
        QThread::currentThread() == QCoreApplication::instance()->thread());
}

bool hasCompositor(xcb_connection_t *connection, xcb_window_t root) {
    int screenNumber = 0;
    auto screens = xcb_setup_roots_iterator(xcb_get_setup(connection));
    for (; screens.rem && screens.data->root != root; xcb_screen_next(&screens)) ++screenNumber;
    if (!screens.rem) return false;
    const auto name = QByteArray("_NET_WM_CM_S") + QByteArray::number(screenNumber);
    auto atom = ownReply(xcb_intern_atom_reply(connection,
        xcb_intern_atom(connection, true, name.size(), name.constData()), nullptr));
    if (!atom || atom->atom == XCB_ATOM_NONE) return false;
    auto owner = ownReply(xcb_get_selection_owner_reply(connection,
        xcb_get_selection_owner(connection, atom->atom), nullptr));
    return owner && owner->owner != XCB_WINDOW_NONE;
}

} // namespace

bool configureXcbFrame(QWindow &body, const QSize &size, int margin, bool resizeOnly) {
    assertUiThread();
    if (!body.handle() || QGuiApplication::platformName() != QLatin1String("xcb")) return false;
    auto *native = QGuiApplication::platformNativeInterface();
    auto *connection = native ? static_cast<xcb_connection_t *>(
        native->nativeResourceForWindow(QByteArrayLiteral("connection"), &body)) : nullptr;
    if (!connection || xcb_connection_has_error(connection)) return false;
    const auto id = static_cast<xcb_window_t>(body.winId());
    const auto dpr = body.devicePixelRatio();
    const int m = qRound(margin * dpr);
    const int width = qRound(size.width() * dpr) - 2 * m;
    const int height = qRound(size.height() * dpr) - 2 * m;
    if (margin && (width <= 0 || height <= 0 || width > UINT16_MAX || height > UINT16_MAX)) return false;
    const xcb_rectangle_t rect{int16_t(m), int16_t(m), uint16_t(width), uint16_t(height)};
    // Only the INPUT rectangle changes during an interactive resize.
    // Avoid synchronous compositor/atom queries on every mouse move.
    if (resizeOnly && margin) {
        xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT,
            XCB_CLIP_ORDERING_UNSORTED, id, 0, 0, 1, &rect);
        xcb_flush(connection);
        return true;
    }
    constexpr char name[] = "_GTK_FRAME_EXTENTS";
    auto atom = ownReply(xcb_intern_atom_reply(connection,
        xcb_intern_atom(connection, false, sizeof(name) - 1, name), nullptr));
    if (!atom) return false;
    if (!margin) {
        xcb_delete_property(connection, id, atom->atom);
        xcb_shape_mask(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, id, 0, 0, XCB_NONE);
        xcb_flush(connection);
        return true;
    }
    auto geometry = ownReply(xcb_get_geometry_reply(connection, xcb_get_geometry(connection, id), nullptr));
    if (!geometry || !hasCompositor(connection, geometry->root)) return false;
    const auto *shape = xcb_get_extension_data(connection, &xcb_shape_id);
    if (!shape || !shape->present) return false;
    if (!requestSucceeded(connection, xcb_shape_rectangles_checked(connection,
        XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, id, 0, 0, 1, &rect))) return false;
    const uint32_t extents[] = {uint32_t(m), uint32_t(m), uint32_t(m), uint32_t(m)};
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, id, atom->atom, XCB_ATOM_CARDINAL, 32, 4, extents);
    xcb_flush(connection);
    return true;
}

} // namespace MeetingUI
