// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_classifyCredentialRejection(
        JNIEnv* env, jclass, jint code) {
    return cohavora::jni::JniBoundary<jint>(env, 0, [&]() -> jint {
        return static_cast<jint>(cohavora_auth_classify_credential_rejection(code));
    });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_canRetryWithoutResponse(
        JNIEnv* env, jclass, jstring path) {
    try {
        if (!path) return JNI_FALSE;
        const auto utf8 = cohavora::jni::JStringToUtf8(env, path);
        return cohavora_auth_can_retry_without_response(utf8.c_str()) != 0 ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_classifyRejectionV2(
        JNIEnv* env, jclass, jint httpStatus, jint businessCode, jstring reason) {
    try {
        const auto utf8 = reason ? cohavora::jni::JStringToUtf8(env, reason) : std::string{};
        return static_cast<jint>(cohavora_auth_classify_rejection_v2(
            httpStatus, businessCode, utf8.empty() ? nullptr : utf8.c_str()));
    } catch (...) {
        return COHAVORA_CRED_V2_NONE;
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_canReplayAfterRefresh(
        JNIEnv* env, jclass, jstring path) {
    try {
        if (!path) return JNI_FALSE;
        const auto utf8 = cohavora::jni::JStringToUtf8(env, path);
        return cohavora_auth_can_replay_after_refresh(utf8.c_str()) != 0 ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_nextProactiveRefreshDelayMs(
        JNIEnv* env, jclass, jlong clientNowMs, jlong serverClockOffsetMs,
        jlong accessIssuedAtMs, jlong accessExpiresAtMs, jint jitterPermille) {
    return cohavora::jni::JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return static_cast<jlong>(cohavora_auth_next_proactive_refresh_delay_ms(
            clientNowMs, serverClockOffsetMs, accessIssuedAtMs, accessExpiresAtMs, jitterPermille));
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_decideRecoveryAction(
        JNIEnv* env, jclass, jint rejectionV2, jboolean refreshTransportFailed, jboolean hasRefreshToken) {
    return cohavora::jni::JniBoundary<jint>(env, 0, [&]() -> jint {
        return static_cast<jint>(cohavora_auth_decide_recovery_action(
            rejectionV2,
            refreshTransportFailed == JNI_TRUE ? 1u : 0u,
            hasRefreshToken == JNI_TRUE ? 1u : 0u));
    });
}

namespace {

jintArray MakeIntArray(JNIEnv* env, const jint* values, jsize count) {
    if (!env || !values || count <= 0) return nullptr;
    jintArray arr = env->NewIntArray(count);
    if (!arr || env->ExceptionCheck()) {
        cohavora::jni::ClearPendingJavaException(env);
        if (arr) env->DeleteLocalRef(arr);
        return nullptr;
    }
    env->SetIntArrayRegion(arr, 0, count, values);
    if (env->ExceptionCheck()) {
        cohavora::jni::ClearPendingJavaException(env);
        env->DeleteLocalRef(arr);
        return nullptr;
    }
    return arr;
}

jintArray PackLogoutEffect(JNIEnv* env, const cohavora_biometric_logout_effect& eff) {
    const jint out[6] = {
        static_cast<jint>(eff.should_revoke_server_token),
        static_cast<jint>(eff.should_clear_saved_credentials),
        static_cast<jint>(eff.should_clear_biometric_binding),
        static_cast<jint>(eff.should_set_locked_by_user),
        static_cast<jint>(eff.should_stop_event_stream),
        static_cast<jint>(eff.should_unbind_push_token),
    };
    return MakeIntArray(env, out, 6);
}

} // namespace

extern "C" JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_evaluateBiometricPolicy(
        JNIEnv* env,
        jclass,
        jboolean hasSavedToken,
        jboolean biometricProtected,
        jboolean deviceBiometricReady,
        jboolean lockedByUser,
        jboolean exitedFromError,
        jboolean rememberAccount,
        jboolean enrollPromptDismissed,
        jboolean isGuest,
        jboolean isColdStart,
        jboolean biometricPromptActive) {
    return cohavora::jni::JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        cohavora_biometric_policy_input in{};
        in.struct_size = sizeof(in);
        in.has_saved_token = (hasSavedToken == JNI_TRUE) ? 1u : 0u;
        in.biometric_protected = (biometricProtected == JNI_TRUE) ? 1u : 0u;
        in.device_biometric_ready = (deviceBiometricReady == JNI_TRUE) ? 1u : 0u;
        in.locked_by_user = (lockedByUser == JNI_TRUE) ? 1u : 0u;
        in.exited_from_error = (exitedFromError == JNI_TRUE) ? 1u : 0u;
        in.remember_account = (rememberAccount == JNI_TRUE) ? 1u : 0u;
        in.enroll_prompt_dismissed = (enrollPromptDismissed == JNI_TRUE) ? 1u : 0u;
        in.is_guest = (isGuest == JNI_TRUE) ? 1u : 0u;
        in.is_cold_start = (isColdStart == JNI_TRUE) ? 1u : 0u;
        in.biometric_prompt_active = (biometricPromptActive == JNI_TRUE) ? 1u : 0u;

        cohavora_biometric_policy_decision dec{};
        dec.struct_size = sizeof(dec);
        if (cohavora_biometric_policy_evaluate(&in, &dec) != COHAVORA_BIZ_STATUS_OK) {
            const jint fallback[7] = {
                COHAVORA_BIO_LOGIN_PASSWORD_ONLY,
                COHAVORA_BIO_LOGOUT_DIRECT_REVOKE,
                0, 0, 0, 0, 0
            };
            return MakeIntArray(env, fallback, 7);
        }
        const jint out[7] = {
            static_cast<jint>(dec.login_mode),
            static_cast<jint>(dec.logout_mode),
            static_cast<jint>(dec.should_auto_prompt_biometric),
            static_cast<jint>(dec.should_invalidate_biometric_binding),
            static_cast<jint>(dec.should_show_enroll_prompt),
            static_cast<jint>(dec.show_password_form_and_biometric_card_only),
            static_cast<jint>(dec.should_hide_unprotected_resume),
        };
        return MakeIntArray(env, out, 7);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_onBiometricLogoutChoice(
        JNIEnv* env,
        jclass,
        jboolean biometricProtected,
        jint choice) {
    return cohavora::jni::JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        cohavora_biometric_logout_effect eff{};
        eff.struct_size = sizeof(eff);
        (void)cohavora_biometric_policy_on_logout_choice(
            (biometricProtected == JNI_TRUE) ? 1u : 0u,
            choice,
            &eff);
        return PackLogoutEffect(env, eff);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_onBiometricServerRejection(
        JNIEnv* env,
        jclass,
        jint rejectionV2) {
    return cohavora::jni::JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        cohavora_biometric_logout_effect eff{};
        eff.struct_size = sizeof(eff);
        (void)cohavora_biometric_policy_on_server_rejection(rejectionV2, &eff);
        return PackLogoutEffect(env, eff);
    });
}
