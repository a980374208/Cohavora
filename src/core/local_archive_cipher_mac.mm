// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/local_archive_cipher.h"

#ifdef Q_OS_MACOS

#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <openssl/crypto.h>

namespace OpenMeeting {
namespace {

NSString *const kMacArchiveKeychainService = @"com.cohavora.openmeeting.archive";
NSString *const kMacArchiveKeychainAccount = @"master-dek-ver2";

} // namespace

std::optional<QByteArray> loadMacArchiveMasterKey() {
    @autoreleasepool {
        NSDictionary *query = @{
            (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: kMacArchiveKeychainService,
            (__bridge id)kSecAttrAccount: kMacArchiveKeychainAccount,
            (__bridge id)kSecReturnData: @YES,
            (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
        };
        CFTypeRef itemRef = nullptr;
        OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)query, &itemRef);
        if (st != errSecSuccess || !itemRef) {
            return std::nullopt;
        }
        NSData *data = CFBridgingRelease(itemRef);
        if (static_cast<int>(data.length) != LocalArchiveCipher::kKeyLength) {
            return std::nullopt;
        }
        return QByteArray(static_cast<const char *>(data.bytes), static_cast<int>(data.length));
    }
}

bool saveMacArchiveMasterKey(const QByteArray &key) {
    if (key.size() != LocalArchiveCipher::kKeyLength) {
        return false;
    }
    @autoreleasepool {
        NSData *secretData = [NSData dataWithBytes:key.constData()
                                            length:static_cast<NSUInteger>(key.size())];
        NSDictionary *baseQuery = @{
            (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: kMacArchiveKeychainService,
            (__bridge id)kSecAttrAccount: kMacArchiveKeychainAccount,
        };
        NSDictionary *attrs = @{
            (__bridge id)kSecValueData: secretData,
            (__bridge id)kSecAttrAccessible: (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly,
        };
        OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)baseQuery, (__bridge CFDictionaryRef)attrs);
        if (st == errSecItemNotFound) {
            NSMutableDictionary *addQuery = [baseQuery mutableCopy];
            [addQuery addEntriesFromDictionary:attrs];
            st = SecItemAdd((__bridge CFDictionaryRef)addQuery, nullptr);
        }
        return st == errSecSuccess;
    }
}

} // namespace OpenMeeting

#endif // Q_OS_MACOS
