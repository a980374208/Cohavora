// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/game_overlay_support.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QWidget>

#import <AppKit/AppKit.h>

namespace MeetingUI::Platform {

void configureGameOverlayWindow(QWidget *overlayWindow, bool clickThrough) {
    if (!overlayWindow) {
        return;
    }

    overlayWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
    overlayWindow->setAttribute(Qt::WA_TransparentForMouseEvents, clickThrough);

    const WId wid = overlayWindow->winId();
    if (!wid) {
        return;
    }

    auto *nativeObj = reinterpret_cast<NSObject *>(wid);
    NSWindow *nsWindow = nil;
    if ([nativeObj isKindOfClass:[NSView class]]) {
        nsWindow = [static_cast<NSView *>(nativeObj) window];
    } else if ([nativeObj isKindOfClass:[NSWindow class]]) {
        nsWindow = static_cast<NSWindow *>(nativeObj);
    }
    if (!nsWindow) {
        return;
    }

    [nsWindow setLevel:NSFloatingWindowLevel];
    [nsWindow setIgnoresMouseEvents:(clickThrough ? YES : NO)];
    NSWindowCollectionBehavior behavior = [nsWindow collectionBehavior];
    behavior |= (NSWindowCollectionBehaviorCanJoinAllSpaces |
                 NSWindowCollectionBehaviorFullScreenAuxiliary);
    [nsWindow setCollectionBehavior:behavior];
}

bool isGameOverlayClickThroughSupported() {
    if (!QCoreApplication::instance()) {
        return false;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    return !platform.contains(QStringLiteral("offscreen")) &&
           !platform.contains(QStringLiteral("minimal"));
}

} // namespace MeetingUI::Platform
