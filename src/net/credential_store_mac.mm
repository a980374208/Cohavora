// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/net/credential_store.h"

#ifdef Q_OS_MACOS

#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <openssl/crypto.h>

namespace OpenMeeting {
namespace {

constexpr auto kDisabledKey = "auth/restoreDisabled";
NSString *const kMacKeychainService = @"com.cohavora.openmeeting.session";

void cleanseByteArray(QByteArray &bytes) {
    if (!bytes.isEmpty()) {
        OPENSSL_cleanse(bytes.data(), static_cast<size_t>(bytes.size()));
        bytes.clear();
    }
}

NSString *keychainAccountKey(const QString &service, const QString &account) {
    const QString key = canonicalServiceUrl(service) + QLatin1Char('|') + account;
    return [NSString stringWithUTF8String:key.toUtf8().constData()];
}

class MacKeychainCredentialStore final : public CredentialStore {
public:
    explicit MacKeychainCredentialStore(QSettings &settings) : settings_(settings) {
        settings_.setFallbacksEnabled(false);
    }

    CredentialStatus clear() override {
        settings_.setValue(kDisabledKey, true);
        removeLegacyKeysLocked();
        settings_.sync();
        const bool disabled = settings_.status() == QSettings::NoError;

        @autoreleasepool {
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: kMacKeychainService,
            };
            OSStatus st = SecItemDelete((__bridge CFDictionaryRef)query);
            const bool keychainOk = (st == errSecSuccess || st == errSecItemNotFound);
            return (disabled && keychainOk) ? CredentialStatus::Empty : CredentialStatus::CleanupFailed;
        }
    }

    CredentialLoadResult load(const QString &service, const QString &account) override {
        settings_.sync();
        if (settings_.status() != QSettings::NoError) {
            return {CredentialStatus::Unavailable, {}};
        }
        if (settings_.value(kDisabledKey, true).toBool()) {
            return {CredentialStatus::Empty, {}};
        }
        if (!serviceAllowsCredentialPersistence(service) || account.isEmpty()) {
            return {CredentialStatus::Empty, {}};
        }
        @autoreleasepool {
            NSString *acctKey = keychainAccountKey(service, account);
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: kMacKeychainService,
                (__bridge id)kSecAttrAccount: acctKey ?: @"",
                (__bridge id)kSecReturnData: @YES,
                (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
            };
            CFTypeRef itemRef = nullptr;
            OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)query, &itemRef);
            if (st == errSecItemNotFound) {
                return {CredentialStatus::Empty, {}};
            }
            if (st != errSecSuccess || !itemRef) {
                if (st == errSecUserCanceled) return {CredentialStatus::Cancelled, {}};
                if (st == errSecAuthFailed) return {CredentialStatus::Denied, {}};
                if (st == errSecInteractionNotAllowed) return {CredentialStatus::Locked, {}};
                return {CredentialStatus::Unavailable, {}};
            }
            NSData *data = CFBridgingRelease(itemRef);
            QByteArray plain(static_cast<const char *>(data.bytes), static_cast<int>(data.length));
            auto result = deserializeStoredSessionJson(plain, service, account);
            cleanseByteArray(plain);
            if (result.status != CredentialStatus::Ready) {
                return {clear() == CredentialStatus::Empty
                            ? CredentialStatus::InvalidRecord
                            : CredentialStatus::CleanupFailed,
                        {}};
            }
            return result;
        }
    }

    CredentialStatus save(const StoredSession &record) override {
        if (!serviceAllowsCredentialPersistence(record.service) ||
            canonicalServiceUrl(record.service) != record.service ||
            record.account.isEmpty() || record.user.token.isEmpty() || record.user.userId.isEmpty()) {
            return CredentialStatus::SaveFailed;
        }
        if (!record.sessionId.isEmpty()) {
            const auto existing = load(record.service, record.account);
            if (existing.status == CredentialStatus::Ready &&
                existing.session.sessionId == record.sessionId &&
                existing.session.tokenVersion > record.tokenVersion) {
                return CredentialStatus::Ready;
            }
        }
        QByteArray plain = serializeStoredSessionJson(record);
        if (plain.isEmpty()) {
            return CredentialStatus::SaveFailed;
        }

        OSStatus st = errSecSuccess;
        @autoreleasepool {
            NSString *acctKey = keychainAccountKey(record.service, record.account);
            NSData *secretData = [NSData dataWithBytes:plain.constData()
                                                length:static_cast<NSUInteger>(plain.size())];
            NSDictionary *baseQuery = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: kMacKeychainService,
                (__bridge id)kSecAttrAccount: acctKey ?: @"",
            };
            NSDictionary *attrs = @{
                (__bridge id)kSecValueData: secretData,
                (__bridge id)kSecAttrAccessible: (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly,
            };
            st = SecItemUpdate((__bridge CFDictionaryRef)baseQuery, (__bridge CFDictionaryRef)attrs);
            if (st == errSecItemNotFound) {
                NSMutableDictionary *addQuery = [baseQuery mutableCopy];
                [addQuery addEntriesFromDictionary:attrs];
                st = SecItemAdd((__bridge CFDictionaryRef)addQuery, nullptr);
            }
        }
        cleanseByteArray(plain);
        if (st != errSecSuccess) {
            return CredentialStatus::SaveFailed;
        }
        settings_.setValue(kDisabledKey, false);
        removeLegacyKeysLocked();
        settings_.sync();
        return settings_.status() == QSettings::NoError
            ? CredentialStatus::Ready
            : CredentialStatus::SaveFailed;
    }

private:
    void removeLegacyKeysLocked() {
        settings_.remove("auth/protectedSessionV2");
        settings_.remove("auth/protectedSessionV3");
        settings_.remove("auth/password");
        settings_.remove("auth/rememberPassword");
        settings_.remove("auth/autoLogin");
        settings_.remove("user");
    }

    QSettings &settings_;
};

} // namespace

std::unique_ptr<CredentialStore> makeMacCredentialStore(QSettings &settings) {
    return std::make_unique<MacKeychainCredentialStore>(settings);
}

} // namespace OpenMeeting

#endif // Q_OS_MACOS
