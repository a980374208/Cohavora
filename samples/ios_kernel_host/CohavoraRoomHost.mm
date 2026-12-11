// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import "CohavoraRoomHost.h"
#import <AVFoundation/AVFoundation.h>
#import <Security/Security.h>
#include <TargetConditionals.h>

#include <string>

namespace {

template <typename Fn>
NSString *FetchC11String(Fn &&fn) {
    char stack_buf[2048];
    size_t out_len = 0;
    const cohavora_status st = fn(stack_buf, sizeof(stack_buf), &out_len);
    if (st == COHAVORA_STATUS_OK) {
        return [[NSString alloc] initWithBytes:stack_buf
                                        length:out_len
                                      encoding:NSUTF8StringEncoding];
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && out_len > 0) {
        std::string buf(out_len + 1u, '\0');
        size_t len2 = 0;
        if (fn(buf.data(), buf.size(), &len2) == COHAVORA_STATUS_OK) {
            return [[NSString alloc] initWithBytes:buf.data()
                                            length:len2
                                          encoding:NSUTF8StringEncoding];
        }
    }
    return nil;
}

template <typename Fn>
NSString *FetchBusinessC11String(Fn &&fn) {
    char stack_buf[512];
    size_t out_len = 0;
    const cohavora_business_status st = fn(stack_buf, sizeof(stack_buf), &out_len);
    if (st == COHAVORA_BIZ_STATUS_OK) {
        return [[NSString alloc] initWithBytes:stack_buf
                                        length:out_len
                                      encoding:NSUTF8StringEncoding];
    }
    if (st == COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && out_len > 0) {
        std::string buf(out_len + 1u, '\0');
        size_t len2 = 0;
        if (fn(buf.data(), buf.size(), &len2) == COHAVORA_BIZ_STATUS_OK) {
            return [[NSString alloc] initWithBytes:buf.data()
                                            length:len2
                                          encoding:NSUTF8StringEncoding];
        }
    }
    return nil;
}

} // namespace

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

@implementation CohavoraRemoteControlInputShaper {
    cohavora_rc_input_shaper *_shaper;
}
- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    _shaper = cohavora_rc_input_shaper_create();
    if (!_shaper) return nil;
    return self;
}
- (void)dealloc {
    if (_shaper) {
        cohavora_rc_input_shaper_destroy(_shaper);
        _shaper = nullptr;
    }
}
- (void)reset {
    if (_shaper) {
        cohavora_rc_input_shaper_reset(_shaper);
    }
}
- (cohavora_business_status)offerInput:(const cohavora_rc_input *)input
                                 nowMs:(uint64_t)nowMs
                      softBackpressure:(BOOL)softBackpressure
                              outBatch:(cohavora_rc_input *)outBatch
                         maxBatchCount:(size_t)maxBatchCount
                              outCount:(size_t *)outCount {
    return cohavora_rc_input_shaper_offer(
        _shaper, input, nowMs, softBackpressure ? 1u : 0u, outBatch, maxBatchCount, outCount);
}
- (cohavora_business_status)flushAtNowMs:(uint64_t)nowMs
                        softBackpressure:(BOOL)softBackpressure
                                outBatch:(cohavora_rc_input *)outBatch
                           maxBatchCount:(size_t)maxBatchCount
                                outCount:(size_t *)outCount {
    return cohavora_rc_input_shaper_flush(
        _shaper, nowMs, softBackpressure ? 1u : 0u, outBatch, maxBatchCount, outCount);
}
@end

@implementation CohavoraChatTextDeduplicator {
    cohavora_chat_text_dedup *_dedup;
}
- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    _dedup = cohavora_chat_text_dedup_create();
    if (!_dedup) return nil;
    return self;
}
- (void)dealloc {
    if (_dedup) {
        cohavora_chat_text_dedup_destroy(_dedup);
        _dedup = nullptr;
    }
}
- (void)clear {
    if (_dedup) {
        cohavora_chat_text_dedup_clear(_dedup);
    }
}
- (BOOL)tryAdmitWithCoordinatorSession:(uint64_t)coordinatorSession
                  nativeRoomGeneration:(uint64_t)nativeRoomGeneration
                participantIncarnation:(uint64_t)participantIncarnation
                    encryptionRevision:(uint64_t)encryptionRevision
                               roomSid:(NSString *)roomSid
                        senderIdentity:(NSString *)senderIdentity
                             wireMsgId:(NSString *)wireMsgId
                                 nowMs:(int64_t)nowMs {
    return cohavora_chat_text_dedup_try_admit(
        _dedup,
        coordinatorSession,
        nativeRoomGeneration,
        participantIncarnation,
        encryptionRevision,
        roomSid ? roomSid.UTF8String : nullptr,
        senderIdentity.UTF8String,
        wireMsgId.UTF8String,
        nowMs) != 0;
}
+ (NSString *)formatRemoteUiIdWithSenderIdentity:(NSString *)senderIdentity
                                       wireMsgId:(NSString *)wireMsgId
                                             seq:(int64_t)seq
                                    localCounter:(uint64_t)localCounter {
    return FetchBusinessC11String([&](char *buf, size_t cap, size_t *out_len) {
        return cohavora_chat_format_remote_ui_id(
            senderIdentity ? senderIdentity.UTF8String : nullptr,
            wireMsgId ? wireMsgId.UTF8String : nullptr,
            seq,
            localCounter,
            buf,
            cap,
            out_len);
    });
}
+ (BOOL)canRemoteRecallWithActorIdentity:(NSString *)actorIdentity
                             entryIsMine:(BOOL)entryIsMine
                     entrySenderIdentity:(NSString *)entrySenderIdentity {
    return cohavora_chat_can_remote_recall(
        actorIdentity ? actorIdentity.UTF8String : nullptr,
        entryIsMine ? 1u : 0u,
        entrySenderIdentity ? entrySenderIdentity.UTF8String : nullptr) != 0;
}
@end

@implementation CohavoraBiometricPolicyBridge
+ (cohavora_business_status)evaluateWithInput:(const cohavora_biometric_policy_input *)input
                                  outDecision:(cohavora_biometric_policy_decision *)outDecision {
    return cohavora_biometric_policy_evaluate(input, outDecision);
}
+ (cohavora_business_status)logoutEffectForBiometricProtected:(BOOL)biometricProtected
                                                       choice:(cohavora_biometric_logout_choice)choice
                                                    outEffect:(cohavora_biometric_logout_effect *)outEffect {
    return cohavora_biometric_policy_on_logout_choice(
        biometricProtected ? 1u : 0u, static_cast<int32_t>(choice), outEffect);
}
+ (cohavora_business_status)logoutEffectForServerRejection:(int32_t)rejectionV2
                                                 outEffect:(cohavora_biometric_logout_effect *)outEffect {
    return cohavora_biometric_policy_on_server_rejection(rejectionV2, outEffect);
}
@end

@implementation CohavoraRoomHost {
    cohavora_kernel_runtime *_runtime;
}
- (cohavora_kernel_runtime *)runtime {
    return _runtime;
}
- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    cohavora_kernel_config config{};
    config.struct_size = sizeof(config);
#if TARGET_OS_IPHONE
    config.platform_identity.os = "ios";
#else
    config.platform_identity.os = "macos";
#endif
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
        cohavora_room_danmaku_retire(room);
        cohavora_room_poll_retire(room);
        cohavora_room_destroy_with_completion(room, [](void *context) {
            cohavora_kernel_shutdown(static_cast<cohavora_kernel_runtime *>(context));
        }, runtime);
    } else if (runtime) {
        cohavora_kernel_shutdown(runtime);
    }
}
- (void)dealloc { [self close]; }

#pragma mark - Domain A: Media Effects & 3A

- (cohavora_status)registerMediaPackDirectory:(NSString *)dirPath {
    return cohavora_media_plugin_register_pack_dir(_runtime, dirPath.UTF8String);
}

- (NSString *)importChvpackAtPath:(NSString *)chvpackPath
             requireE2eeSignature:(BOOL)requireE2eeSignature
                        outStatus:(cohavora_status *)outStatus {
    char pack_id[256] = {};
    const cohavora_status st = cohavora_media_plugin_import_chvpack(
        _runtime,
        chvpackPath.UTF8String,
        requireE2eeSignature ? 1u : 0u,
        pack_id,
        sizeof(pack_id));
    if (outStatus) *outStatus = st;
    if (st != COHAVORA_STATUS_OK) return nil;
    return [NSString stringWithUTF8String:pack_id];
}

- (NSString *)mediaPluginCatalogJson {
    return FetchC11String([&](char *buf, size_t cap, size_t *out_len) {
        return cohavora_media_plugin_list_catalog_json(_runtime, buf, cap, out_len);
    });
}

- (NSString *)mediaPluginSchemaJsonForId:(NSString *)pluginId {
    return FetchC11String([&](char *buf, size_t cap, size_t *out_len) {
        return cohavora_media_plugin_get_schema_json(
            _runtime, pluginId.UTF8String, buf, cap, out_len);
    });
}

- (cohavora_status)setMediaPluginId:(NSString *)pluginId active:(BOOL)active e2eeRequired:(BOOL)e2eeRequired {
    return cohavora_media_plugin_set_active(
        _runtime, pluginId.UTF8String, active ? 1u : 0u, e2eeRequired ? 1u : 0u);
}

- (cohavora_status)setVideoEffectConfigJson:(NSString *)configJson {
    return cohavora_video_effect_set_config_json(_runtime, configJson.UTF8String);
}

- (NSString *)videoEffectConfigJson {
    return FetchC11String([&](char *buf, size_t cap, size_t *out_len) {
        return cohavora_video_effect_get_config_json(_runtime, buf, cap, out_len);
    });
}

- (cohavora_status)attachVideoEffectSource:(cohavora_video_source *)source {
    return cohavora_video_effect_attach_source(_runtime, source);
}

- (cohavora_status)detachVideoEffectSource:(cohavora_video_source *)source {
    return cohavora_video_effect_detach_source(_runtime, source);
}

- (cohavora_status)setAudioDenoiseMode:(cohavora_audio_ns_mode)mode
                             forSource:(cohavora_audio_source *)source
                              pluginId:(NSString *)pluginId
                           optionsJson:(NSString *)optionsJson {
    return cohavora_audio_denoise_set_mode(
        source,
        static_cast<int32_t>(mode),
        pluginId ? pluginId.UTF8String : nullptr,
        optionsJson ? optionsJson.UTF8String : nullptr);
}

- (cohavora_status)audio3ADirectiveForSource:(const cohavora_audio_source *)source
                                outDirective:(cohavora_platform_3a_directive *)outDirective {
    return cohavora_audio_denoise_get_3a_directive(source, outDirective);
}

- (BOOL)applyAudioSession3ADirectiveForSource:(const cohavora_audio_source *)source
                                 outDirective:(cohavora_platform_3a_directive *)outDirective
                                        error:(NSError **)error {
    cohavora_platform_3a_directive dir{};
    dir.struct_size = sizeof(dir);
    if (source) {
        if (cohavora_audio_denoise_get_3a_directive(source, &dir) != COHAVORA_STATUS_OK) {
            return NO;
        }
    } else {
        dir.keep_platform_aec = 1;
        dir.disable_platform_ns = 0;
        dir.keep_platform_agc = 1;
    }
    if (outDirective) {
        *outDirective = dir;
    }
#if TARGET_OS_IPHONE
    AVAudioSession *session = [AVAudioSession sharedInstance];
    AVAudioSessionMode targetMode =
        (dir.keep_platform_aec != 0) ? AVAudioSessionModeVoiceChat : AVAudioSessionModeDefault;
    AVAudioSessionCategoryOptions opts =
        AVAudioSessionCategoryOptionAllowBluetooth | AVAudioSessionCategoryOptionDefaultToSpeaker;
    return [session setCategory:AVAudioSessionCategoryPlayAndRecord
                           mode:targetMode
                        options:opts
                          error:error];
#else
    (void)error;
    return YES;
#endif
}

- (cohavora_status)audioDiagnosticsForSource:(const cohavora_audio_source *)source
                              outDiagnostics:(cohavora_audio_uplink_diagnostics *)outDiag {
    return cohavora_audio_source_get_diagnostics(source, outDiag);
}

#pragma mark - Domain C: Danmaku & Poll

- (cohavora_status)configureDanmaku:(const cohavora_danmaku_config *)config
                          callbacks:(const cohavora_danmaku_callbacks *)callbacks {
    return cohavora_room_danmaku_configure(_room, config, callbacks);
}

- (cohavora_status)updateDanmakuViewport:(const cohavora_danmaku_viewport *)viewport {
    return cohavora_room_danmaku_update_viewport(_room, viewport);
}

- (cohavora_status)sendDanmaku:(const cohavora_danmaku_send_input *)input
                  retryAfterMs:(int32_t *)outRetryAfterMs {
    return cohavora_room_danmaku_send(_room, input, outRetryAfterMs);
}

- (cohavora_status)setDanmakuPolicyEnabled:(BOOL)enabled hostOnly:(BOOL)hostOnly {
    return cohavora_room_danmaku_set_policy(_room, enabled ? 1u : 0u, hostOnly ? 1u : 0u);
}

- (cohavora_status)setDanmakuLocalVisible:(BOOL)visible {
    return cohavora_room_danmaku_set_local_visible(_room, visible ? 1u : 0u);
}

- (cohavora_status)setDanmakuAuthorityHostIdentity:(NSString *)hostIdentity
                                     localIsCohost:(BOOL)localIsCohost {
    return cohavora_room_danmaku_set_authority(
        _room, hostIdentity ? hostIdentity.UTF8String : nullptr, localIsCohost ? 1u : 0u);
}

- (void)retireDanmaku {
    if (_room) {
        cohavora_room_danmaku_retire(_room);
    }
}

- (cohavora_status)configurePoll:(const cohavora_poll_config *)config
                       callbacks:(const cohavora_poll_callbacks *)callbacks {
    return cohavora_room_poll_configure(_room, config, callbacks);
}

- (cohavora_status)setPollAuthorityHostIdentity:(NSString *)hostIdentity
                                  localIsCohost:(BOOL)localIsCohost {
    return cohavora_room_poll_set_authority(
        _room, hostIdentity ? hostIdentity.UTF8String : nullptr, localIsCohost ? 1u : 0u);
}

- (cohavora_status)createPollAsyncWithJson:(NSString *)createJson
                                completion:(cohavora_poll_action_done_fn)completion
                                  userData:(void *)userData {
    return cohavora_room_poll_create_async(_room, createJson.UTF8String, completion, userData);
}

- (cohavora_status)castPollVoteAsyncForPollId:(NSString *)pollId
                                optionIndices:(const int32_t *)optionIndices
                                        count:(size_t)count
                                   completion:(cohavora_poll_action_done_fn)completion
                                     userData:(void *)userData {
    return cohavora_room_poll_cast_vote_async(
        _room, pollId.UTF8String, optionIndices, count, completion, userData);
}

- (cohavora_status)managePollAsyncForPollId:(NSString *)pollId
                                     action:(cohavora_poll_manage_action)action
                                 completion:(cohavora_poll_action_done_fn)completion
                                   userData:(void *)userData {
    return cohavora_room_poll_manage_async(
        _room, pollId.UTF8String, static_cast<int32_t>(action), completion, userData);
}

- (cohavora_status)requestPollDetailAsyncForPollId:(NSString *)pollId
                                        completion:(cohavora_poll_detail_done_fn)completion
                                          userData:(void *)userData {
    return [self requestPollDetailAsyncForPollId:pollId offset:0 completion:completion userData:userData];
}

- (cohavora_status)requestPollDetailAsyncForPollId:(NSString *)pollId
                                            offset:(uint32_t)offset
                                        completion:(cohavora_poll_detail_done_fn)completion
                                          userData:(void *)userData {
    return cohavora_room_poll_request_detail_page_async(
        _room, pollId.UTF8String, offset, completion, userData);
}

- (NSString *)exportPollSnapshotForPollId:(NSString *)pollId
                                   format:(cohavora_poll_export_format)format
                                outStatus:(cohavora_status *)outStatus {
    cohavora_status final_st = COHAVORA_STATUS_INTERNAL_ERROR;
    NSString *result = FetchC11String([&](char *buf, size_t cap, size_t *out_len) {
        final_st = cohavora_room_poll_export_snapshot(
            _room, pollId.UTF8String, static_cast<int32_t>(format), buf, cap, out_len);
        return final_st;
    });
    if (outStatus) *outStatus = final_st;
    return result;
}

- (void)retirePoll {
    if (_room) {
        cohavora_room_poll_retire(_room);
    }
}
@end
