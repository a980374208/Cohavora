// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_UserEventRetryNative_delayMs(JNIEnv* env, jclass, jlong initialMs,
                                                      jlong maximumMs, jint attempt,
                                                      jint jitterPermille) {
    return cohavora::jni::JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return cohavora_events_retry_delay_ms(initialMs, maximumMs, attempt, jitterPermille);
    });
}
