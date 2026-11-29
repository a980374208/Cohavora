#include "src/platform/desktop_notification.h"

#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

namespace MeetingUI::Platform {
namespace {

bool HasAppBundleIdentity() {
    NSBundle *bundle = [NSBundle mainBundle];
    return bundle && bundle.bundleIdentifier.length > 0;
}

} // namespace

DesktopNotificationCapabilities QueryDesktopNotificationCapabilities() {
    DesktopNotificationCapabilities caps;
    const bool bundled = HasAppBundleIdentity();
    caps.nativeToastSupported = bundled;
    caps.supportsActivationCallback = false;
    caps.backendName = bundled
        ? QStringLiteral("macos-user-notifications")
        : QStringLiteral("macos-unbundled-tray-fallback");
    return caps;
}

bool PostNativeDesktopNotification(const DesktopNotificationRequest &request) {
    if (!HasAppBundleIdentity()) {
        return false;
    }
    @autoreleasepool {
        UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
        [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                              completionHandler:^(BOOL, NSError *) {}];

        UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
        content.title = request.title.toNSString();
        content.body = request.body.toNSString();
        if (request.category == DesktopNotificationCategory::IncomingCall) {
            content.sound = [UNNotificationSound defaultSound];
        }

        NSString *identifier = request.id.isEmpty()
            ? [[NSUUID UUID] UUIDString]
            : request.id.toNSString();
        UNNotificationRequest *req =
            [UNNotificationRequest requestWithIdentifier:identifier content:content trigger:nil];
        [center addNotificationRequest:req withCompletionHandler:nil];
        return true;
    }
}

} // namespace MeetingUI::Platform
