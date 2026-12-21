// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/agent_secret_store.h"

#ifdef Q_OS_MACOS

#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <openssl/crypto.h>

namespace OpenMeeting {
namespace {

NSString *const kMacAgentKeychainService = @"com.cohavora.openmeeting.agent";
constexpr auto kMacAgentRecordPrefix = "agent/macKeychainRecords/";

QString macRecordMarkerKey(const QString &normalizedId) {
	return QLatin1String(kMacAgentRecordPrefix) + normalizedId;
}

void cleanseQByteArray(QByteArray &bytes) {
	if (!bytes.isEmpty()) {
		OPENSSL_cleanse(bytes.data(), static_cast<size_t>(bytes.size()));
		bytes.clear();
	}
}

class MacKeychainSlotBackend final : public AgentSecretStore::SlotBackend {
public:
	AgentSecretStore::Status saveSecret(
			const QString &normalizedId,
			const QByteArray &plainUtf8,
			QSettings &settings) override {
		if (normalizedId.trimmed().isEmpty() || plainUtf8.isEmpty()) {
			return AgentSecretStore::Status::SaveFailed;
		}
		OSStatus st = errSecSuccess;
		@autoreleasepool {
			NSString *account = [NSString stringWithUTF8String:normalizedId.toUtf8().constData()];
			NSData *secretData = [NSData dataWithBytes:plainUtf8.constData()
												length:static_cast<NSUInteger>(plainUtf8.size())];
			NSDictionary *baseQuery = @{
				(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
				(__bridge id)kSecAttrService: kMacAgentKeychainService,
				(__bridge id)kSecAttrAccount: account ?: @"",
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
		if (st != errSecSuccess) {
			return (st == errSecInteractionNotAllowed || st == errSecAuthFailed || st == errSecUserCanceled)
				? AgentSecretStore::Status::StorageUnavailable
				: AgentSecretStore::Status::SaveFailed;
		}
		settings.setValue(macRecordMarkerKey(normalizedId), true);
		settings.sync();
		if (settings.status() != QSettings::NoError) {
			return AgentSecretStore::Status::SaveFailed;
		}
		return AgentSecretStore::Status::Ok;
	}

	AgentSecretStore::LoadResult loadSecret(
			const QString &normalizedId,
			QSettings &settings) override {
		const QString markerKey = macRecordMarkerKey(normalizedId);
		if (!settings.value(markerKey, false).toBool()) {
			return { AgentSecretStore::Status::Empty, {} };
		}
		@autoreleasepool {
			NSString *account = [NSString stringWithUTF8String:normalizedId.toUtf8().constData()];
			NSDictionary *query = @{
				(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
				(__bridge id)kSecAttrService: kMacAgentKeychainService,
				(__bridge id)kSecAttrAccount: account ?: @"",
				(__bridge id)kSecReturnData: @YES,
				(__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
			};
			CFTypeRef itemRef = nullptr;
			OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)query, &itemRef);
			if (st == errSecItemNotFound) {
				settings.remove(markerKey);
				settings.sync();
				return { AgentSecretStore::Status::Empty, {} };
			}
			if (st != errSecSuccess || !itemRef) {
				return { AgentSecretStore::Status::StorageUnavailable, {} };
			}
			NSData *data = CFBridgingRelease(itemRef);
			QByteArray plain(static_cast<const char *>(data.bytes), static_cast<int>(data.length));
			QString decoded = QString::fromUtf8(plain);
			cleanseQByteArray(plain);
			if (decoded.trimmed().isEmpty()) {
				return { AgentSecretStore::Status::Corrupted, {} };
			}
			return { AgentSecretStore::Status::Ok, std::move(decoded) };
		}
	}

	bool hasPersistedRecord(const QString &normalizedId, const QSettings &settings) const override {
		return settings.value(macRecordMarkerKey(normalizedId), false).toBool();
	}

	AgentSecretStore::Status clearSecret(const QString &normalizedId, QSettings &settings) override {
		OSStatus st = errSecSuccess;
		@autoreleasepool {
			NSString *account = [NSString stringWithUTF8String:normalizedId.toUtf8().constData()];
			NSDictionary *query = @{
				(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
				(__bridge id)kSecAttrService: kMacAgentKeychainService,
				(__bridge id)kSecAttrAccount: account ?: @"",
			};
			st = SecItemDelete((__bridge CFDictionaryRef)query);
		}
		const QString markerKey = macRecordMarkerKey(normalizedId);
		if (settings.contains(markerKey)) {
			settings.remove(markerKey);
			settings.sync();
			if (settings.status() != QSettings::NoError) {
				return AgentSecretStore::Status::SaveFailed;
			}
		}
		return (st == errSecSuccess || st == errSecItemNotFound)
			? AgentSecretStore::Status::Ok
			: AgentSecretStore::Status::SaveFailed;
	}
};

} // namespace

std::unique_ptr<AgentSecretStore::SlotBackend> makeMacAgentSecretSlotBackend() {
	return std::make_unique<MacKeychainSlotBackend>();
}

} // namespace OpenMeeting

#endif // Q_OS_MACOS
