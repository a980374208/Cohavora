// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import <Foundation/Foundation.h>
#include "cohavora_kernel_c.h"
#include "cohavora_media_effect_c.h"
#include "cohavora_danmaku_poll_c.h"
#include "business_c/cohavora_business_c.h"

NS_ASSUME_NONNULL_BEGIN

// Objective-C / Swift wrapper for cohavora_rc_input_shaper (120Hz Move<=30Hz / Wheel<=60Hz / Edge Flush).
@interface CohavoraRemoteControlInputShaper : NSObject
- (nullable instancetype)init;
- (void)reset;
- (cohavora_business_status)offerInput:(const cohavora_rc_input *)input
                                 nowMs:(uint64_t)nowMs
                      softBackpressure:(BOOL)softBackpressure
                              outBatch:(cohavora_rc_input *)outBatch
                         maxBatchCount:(size_t)maxBatchCount
                              outCount:(size_t *)outCount;
- (cohavora_business_status)flushAtNowMs:(uint64_t)nowMs
                        softBackpressure:(BOOL)softBackpressure
                                outBatch:(cohavora_rc_input *)outBatch
                           maxBatchCount:(size_t)maxBatchCount
                                outCount:(size_t *)outCount;
@end

// Objective-C / Swift wrapper for cohavora_chat_text_dedup + Gap-1 scoped UI ID & recall auth.
@interface CohavoraChatTextDeduplicator : NSObject
- (nullable instancetype)init;
- (void)clear;
- (BOOL)tryAdmitWithCoordinatorSession:(uint64_t)coordinatorSession
                  nativeRoomGeneration:(uint64_t)nativeRoomGeneration
                participantIncarnation:(uint64_t)participantIncarnation
                    encryptionRevision:(uint64_t)encryptionRevision
                               roomSid:(nullable NSString *)roomSid
                        senderIdentity:(NSString *)senderIdentity
                             wireMsgId:(NSString *)wireMsgId
                                 nowMs:(int64_t)nowMs;
+ (nullable NSString *)formatRemoteUiIdWithSenderIdentity:(nullable NSString *)senderIdentity
                                                wireMsgId:(nullable NSString *)wireMsgId
                                                      seq:(int64_t)seq
                                             localCounter:(uint64_t)localCounter;
+ (BOOL)canRemoteRecallWithActorIdentity:(nullable NSString *)actorIdentity
                             entryIsMine:(BOOL)entryIsMine
                     entrySenderIdentity:(nullable NSString *)entrySenderIdentity;
@end

// Objective-C / Swift shared C++ BiometricAuthPolicy helpers (Gap-3).
@interface CohavoraBiometricPolicyBridge : NSObject
+ (cohavora_business_status)evaluateWithInput:(const cohavora_biometric_policy_input *)input
                                  outDecision:(cohavora_biometric_policy_decision *)outDecision;
+ (cohavora_business_status)logoutEffectForBiometricProtected:(BOOL)biometricProtected
                                                       choice:(cohavora_biometric_logout_choice)choice
                                                    outEffect:(cohavora_biometric_logout_effect *)outEffect;
+ (cohavora_business_status)logoutEffectForServerRejection:(int32_t)rejectionV2
                                                 outEffect:(cohavora_biometric_logout_effect *)outEffect;
@end

// Use one host queue for calls and teardown. The room handle is borrowed until close.
@interface CohavoraRoomHost : NSObject
@property(nonatomic, readonly, nullable) cohavora_kernel_runtime *runtime;
@property(nonatomic, readonly, nullable) cohavora_room *room;

- (nullable instancetype)init;
- (cohavora_status)connectTo:(NSString *)url token:(NSString *)token
                  completion:(nullable cohavora_completion_fn)completion context:(nullable void *)context;
- (void)close;

// Domain A: Media Effects, Ed25519 .chvpack Assets & AVAudioSession 3A Directive (App Store Gap-5 compliant)
- (cohavora_status)registerMediaPackDirectory:(NSString *)dirPath;
- (nullable NSString *)importChvpackAtPath:(NSString *)chvpackPath
                      requireE2eeSignature:(BOOL)requireE2eeSignature
                                 outStatus:(nullable cohavora_status *)outStatus;
- (nullable NSString *)mediaPluginCatalogJson;
- (nullable NSString *)mediaPluginSchemaJsonForId:(NSString *)pluginId;
- (cohavora_status)setMediaPluginId:(NSString *)pluginId active:(BOOL)active e2eeRequired:(BOOL)e2eeRequired;
- (cohavora_status)setVideoEffectConfigJson:(NSString *)configJson;
- (nullable NSString *)videoEffectConfigJson;
- (cohavora_status)attachVideoEffectSource:(cohavora_video_source *)source;
- (cohavora_status)detachVideoEffectSource:(cohavora_video_source *)source;
- (cohavora_status)setAudioDenoiseMode:(cohavora_audio_ns_mode)mode
                             forSource:(cohavora_audio_source *)source
                              pluginId:(nullable NSString *)pluginId
                           optionsJson:(nullable NSString *)optionsJson;
- (cohavora_status)audio3ADirectiveForSource:(const cohavora_audio_source *)source
                                outDirective:(cohavora_platform_3a_directive *)outDirective;
- (BOOL)applyAudioSession3ADirectiveForSource:(nullable const cohavora_audio_source *)source
                                 outDirective:(nullable cohavora_platform_3a_directive *)outDirective
                                        error:(NSError * _Nullable * _Nullable)error;
- (cohavora_status)audioDiagnosticsForSource:(const cohavora_audio_source *)source
                              outDiagnostics:(cohavora_audio_uplink_diagnostics *)outDiag;

// Domain C: Room Danmaku & Meeting Poll C11 Entrypoints
- (cohavora_status)configureDanmaku:(const cohavora_danmaku_config *)config
                          callbacks:(nullable const cohavora_danmaku_callbacks *)callbacks;
- (cohavora_status)updateDanmakuViewport:(const cohavora_danmaku_viewport *)viewport;
- (cohavora_status)sendDanmaku:(const cohavora_danmaku_send_input *)input
                  retryAfterMs:(nullable int32_t *)outRetryAfterMs;
- (cohavora_status)setDanmakuPolicyEnabled:(BOOL)enabled hostOnly:(BOOL)hostOnly;
- (cohavora_status)setDanmakuLocalVisible:(BOOL)visible;
- (cohavora_status)setDanmakuAuthorityHostIdentity:(nullable NSString *)hostIdentity
                                     localIsCohost:(BOOL)localIsCohost;
- (void)retireDanmaku;

- (cohavora_status)configurePoll:(const cohavora_poll_config *)config
                       callbacks:(nullable const cohavora_poll_callbacks *)callbacks;
- (cohavora_status)setPollAuthorityHostIdentity:(nullable NSString *)hostIdentity
                                  localIsCohost:(BOOL)localIsCohost;
- (cohavora_status)createPollAsyncWithJson:(NSString *)createJson
                                completion:(nullable cohavora_poll_action_done_fn)completion
                                  userData:(nullable void *)userData;
- (cohavora_status)castPollVoteAsyncForPollId:(NSString *)pollId
                                optionIndices:(const int32_t *)optionIndices
                                        count:(size_t)count
                                   completion:(nullable cohavora_poll_action_done_fn)completion
                                     userData:(nullable void *)userData;
- (cohavora_status)managePollAsyncForPollId:(NSString *)pollId
                                     action:(cohavora_poll_manage_action)action
                                 completion:(nullable cohavora_poll_action_done_fn)completion
                                   userData:(nullable void *)userData;
- (cohavora_status)requestPollDetailAsyncForPollId:(NSString *)pollId
                                        completion:(nullable cohavora_poll_detail_done_fn)completion
                                          userData:(nullable void *)userData;
- (cohavora_status)requestPollDetailAsyncForPollId:(NSString *)pollId
                                            offset:(uint32_t)offset
                                        completion:(nullable cohavora_poll_detail_done_fn)completion
                                          userData:(nullable void *)userData;
- (nullable NSString *)exportPollSnapshotForPollId:(NSString *)pollId
                                            format:(cohavora_poll_export_format)format
                                         outStatus:(nullable cohavora_status *)outStatus;
- (void)retirePoll;
@end

NS_ASSUME_NONNULL_END
