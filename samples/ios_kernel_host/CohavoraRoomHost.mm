// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import "CohavoraRoomHost.h"
#import <Security/Security.h>

static int32_t verifyChain(const char *host, const uint8_t *const *ders,
                           const size_t *sizes, size_t count, void *) {
    @autoreleasepool {
        if (!host || !ders || !sizes || !count) return 0;
        NSString *name = [NSString stringWithUTF8String:host];
        if (!name.length) return 0;
        NSMutableArray *chain = [NSMutableArray arrayWithCapacity:count];
        for (size_t i = 0; i < count; ++i) {
            if (!ders[i] || !sizes[i]) return 0;
            NSData *data = [NSData dataWithBytes:ders[i] length:sizes[i]];
            id cert = CFBridgingRelease(SecCertificateCreateWithData(NULL, (__bridge CFDataRef)data));
            if (!cert) return 0;
            [chain addObject:cert];
        }
        SecPolicyRef policy = SecPolicyCreateSSL(true, (__bridge CFStringRef)name);
        if (!policy) return 0;
        SecTrustRef trust = NULL;
        OSStatus status = SecTrustCreateWithCertificates((__bridge CFArrayRef)chain, policy, &trust);
        CFRelease(policy);
        bool trusted = status == errSecSuccess && trust && SecTrustEvaluateWithError(trust, NULL);
        if (trust) CFRelease(trust);
        return trusted;
    }
}

@implementation CohavoraRoomHost {
    cohavora_kernel_runtime *_runtime;
}
- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    cohavora_kernel_config config{};
    config.struct_size = sizeof(config);
    config.platform_identity.os = "ios";
    config.tls_trust.struct_size = sizeof(config.tls_trust);
    config.tls_trust.mode = COHAVORA_TLS_TRUST_HOST_CALLBACK;
    config.tls_trust.verify_fn = verifyChain;
    if (cohavora_kernel_init(&config, &_runtime) != COHAVORA_STATUS_OK) return nil;
    if (cohavora_room_create(_runtime, nullptr, &_room) != COHAVORA_STATUS_OK) return nil;
    return self;
}
- (cohavora_status)connectTo:(NSString *)url token:(NSString *)token
                  completion:(cohavora_completion_fn)completion context:(void *)context {
    cohavora_connect_options options{};
    options.struct_size = sizeof(options);
    options.url = url.UTF8String;
    options.token = token.UTF8String;
    options.auto_subscribe = 1;
    return cohavora_room_connect_async(_room, &options, completion, context);
}
- (void)close {
    auto runtime = _runtime;
    auto room = _room;
    _runtime = nullptr;
    _room = nullptr;
    if (room) {
        cohavora_room_destroy_with_completion(room, [](void *context) {
            cohavora_kernel_shutdown(static_cast<cohavora_kernel_runtime *>(context));
        }, runtime);
    } else if (runtime) {
        cohavora_kernel_shutdown(runtime);
    }
}
- (void)dealloc { [self close]; }
@end
