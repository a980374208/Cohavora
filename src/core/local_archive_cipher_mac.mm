// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/local_archive_cipher.h"

#ifdef Q_OS_MACOS

#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <openssl/crypto.h>

#include <cstring>

namespace OpenMeeting {
namespace {

NSString *const kMacArchiveKeychainService = @"com.cohavora.openmeeting.archive";
NSString *const kMacArchiveKeychainAccount = @"master-dek-ver2";

} // namespace

LocalArchiveCipher::MasterKeyLoadResult loadMacArchiveMasterKey() {
    LocalArchiveCipher::MasterKeyLoadResult result;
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
        if (st == errSecItemNotFound) {
            result.status = LocalArchiveCipher::KeyLoadStatus::Missing;
            return result;
        }
        if (st != errSecSuccess || !itemRef) {
            result.status = LocalArchiveCipher::KeyLoadStatus::TransientFailure;
            return result;
        }
        NSData *data = CFBridgingRelease(itemRef);
        if (static_cast<int>(data.length) != LocalArchiveCipher::kKeyLength || !data.bytes) {
            result.status = LocalArchiveCipher::KeyLoadStatus::TransientFailure;
            return result;
        }
        std::memcpy(result.key.data(), data.bytes, LocalArchiveCipher::kKeyLength);
        result.status = LocalArchiveCipher::KeyLoadStatus::Loaded;
        return result;
    }
}

bool saveMacArchiveMasterKey(const LocalArchiveCipher::MasterKey &key) {
    @autoreleasepool {
        NSData *secretData = [NSData dataWithBytesNoCopy:const_cast<uint8_t *>(key.data())
                                                  length:static_cast<NSUInteger>(key.size())
                                            freeWhenDone:NO];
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
